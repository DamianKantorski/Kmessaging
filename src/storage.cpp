#include "storage.h"

#include "accountdirs.h"

#include "telegram/telegram.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QPointer>
#include <QStandardPaths>
#include <QThreadPool>

#include <algorithm>

Q_LOGGING_CATEGORY(lcStorage, "kmessaging.storage", QtInfoMsg)

using namespace Qt::StringLiterals;

namespace {

Storage *s_storage = nullptr;

// the share of the limit the app's cache may take while Telegram's files
// share it: those are the bulk, and fetched again just as easily
constexpr double kCacheShare = 0.3;

// a file this fresh may still be in use (a file being prepared or sent, a
// recording, a paste waiting in the composer)
constexpr qint64 kFreshMs = 60 * 60 * 1000;

QString cacheRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
}

// Not ours to trim: libsession's own caches (its decryption cache, its node
// list) and Qt's (compiled QML, shaders), working state that the cache
// folder happens to hold
bool skipped(const QString &path)
{
    static const QString root = cacheRoot() + u'/';
    static const QStringList kept{u"session-cache/"_s, u"session-network/"_s,
                                  u"session-cache-dev/"_s, u"session-network-dev/"_s, u"qmlcache/"_s,
                                  u"qtshadercache"_s, u"qtpipelinecache"_s};
    const QString rel = path.mid(root.size());
    return std::any_of(kept.begin(), kept.end(), [&](const QString &k) { return rel.startsWith(k); });
}

struct Entry {
    QString path;
    qint64 size;
    qint64 used;   // the later of read and written
};

struct Trimmed {
    qint64 before = 0;
    qint64 after = 0;
    int removed = 0;
};

// The cache down to budget bytes (budget < 0: only counted), the least
// recently used first. Runs on a pool thread.
Trimmed trim(qint64 budget, bool all)
{
    std::vector<Entry> files;
    Trimmed t;
    QDirIterator it(cacheRoot(), QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo fi = it.nextFileInfo();
        if (skipped(fi.filePath()))
            continue;
        const qint64 used = std::max(fi.lastRead().toMSecsSinceEpoch(), fi.lastModified().toMSecsSinceEpoch());
        files.push_back({fi.filePath(), fi.size(), used});
        t.before += fi.size();
    }
    t.after = t.before;
    if (budget < 0 || (t.before <= budget && !all))
        return t;
    std::sort(files.begin(), files.end(), [](const Entry &a, const Entry &b) { return a.used < b.used; });
    const qint64 fresh = QDateTime::currentMSecsSinceEpoch() - kFreshMs;
    for (const Entry &e : files) {
        if (!all && t.after <= budget)
            break;
        if (e.used > fresh)
            continue;
        if (QFile::remove(e.path)) {
            t.after -= e.size;
            ++t.removed;
        }
    }
    return t;
}

qint64 dirSize(const QString &dir)
{
    qint64 n = 0;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext())
        n += it.nextFileInfo().size();
    return n;
}

} // namespace

Storage::Storage(QObject *parent)
    : QObject(parent)
{
    s_storage = this;
    // a while after start (the accounts first), then every few hours
    m_timer.setInterval(6 * 60 * 60 * 1000);
    connect(&m_timer, &QTimer::timeout, this, &Storage::enforce);
    m_timer.start();
    QTimer::singleShot(60 * 1000, this, &Storage::enforce);
}

void Storage::setLimitMb(int mb)
{
    mb = std::max(0, mb);
    if (m_limitMb == mb)
        return;
    m_limitMb = mb;
    Q_EMIT limitChanged();
    // a new limit applies at once
    enforce();
}

Storage *Storage::create(QQmlEngine *, QJSEngine *)
{
    auto *s = s_storage ? s_storage : new Storage(nullptr);
    QQmlEngine::setObjectOwnership(s, QQmlEngine::CppOwnership);
    return s;
}

void Storage::begin()
{
    if (m_busy++ == 0)
        Q_EMIT changed();
}

void Storage::end()
{
    if (--m_busy == 0)
        Q_EMIT changed();
}

void Storage::refresh()
{
    trimCache(-1, false);
    trimTelegram(-1, false);
    countKept();
}

void Storage::enforce()
{
    const qint64 limit = qint64(m_limitMb) * 1024 * 1024;
    if (limit <= 0) {
        refresh();
        return;
    }
    countKept();
    // on its own the cache has it all; beside Telegram's files, what they
    // leave, but no less than its share (then Telegram's are trimmed to the rest)
    TelegramClient *tg = TelegramClient::instance();
    if (!tg || !tg->isConnected()) {
        trimCache(limit, false);
        return;
    }
    begin();
    QPointer<Storage> self(this);
    tg->filesSize([self, limit](qint64 tgBytes) {
        if (!self)
            return;
        const qint64 share = qint64(limit * kCacheShare);
        self->trimCache(tgBytes < 0 ? limit : std::max(share, limit - tgBytes), false);
        self->end();
    });
}

void Storage::clearCache()
{
    qCInfo(lcStorage) << "clearing the cache";
    trimCache(0, true);
    trimTelegram(0, true);
    countKept();
}

void Storage::trimCache(qint64 budget, bool all)
{
    begin();
    QPointer<Storage> self(this);
    QThreadPool::globalInstance()->start([self, budget, all] {
        const Trimmed t = trim(budget, all);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, t, budget, all] {
            if (!self)
                return;
            if (t.removed)
                qCInfo(lcStorage) << "cache" << t.before << "→" << t.after << "bytes," << t.removed << "files removed";
            self->m_cache = t.after;
            // the limit's rest for Telegram, now the cache's size is known
            const qint64 limit = qint64(self->m_limitMb) * 1024 * 1024;
            if (budget >= 0 && !all && limit > 0)
                self->trimTelegram(std::max<qint64>(limit - t.after, 0), false);
            self->end();
        }, Qt::QueuedConnection);
    });
}

void Storage::trimTelegram(qint64 bytes, bool all)
{
    TelegramClient *tg = TelegramClient::instance();
    if (!tg) {
        m_telegram = -1;
        Q_EMIT changed();
        return;
    }
    begin();
    QPointer<Storage> self(this);
    auto done = [self](qint64 size) {
        if (!self)
            return;
        self->m_telegram = size;
        self->end();
    };
    if (bytes < 0 && !all)
        tg->filesSize(done);
    else
        tg->trimFiles(all ? 0 : bytes, done);
}

// the accounts' data: ours (minus Telegram's files, counted apart) and the
// bridge daemon's
void Storage::countKept()
{
    begin();
    QPointer<Storage> self(this);
    QThreadPool::globalInstance()->start([self] {
        const QString app = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        const QString bridged = accountdirs::bridged(QStringLiteral(KMESSAGING_BRIDGED));
        // (the dev flavour's accounts are beside the common folder, which has
        // the stable one's: not this app's to count)
        qint64 kept = dirSize(app) - dirSize(accountdirs::telegram() + u"/files"_s)
            // (Android: inside the first already)
            + (bridged.startsWith(app + u'/') ? 0 : dirSize(bridged));
        if (accountdirs::kDev)
            kept += dirSize(accountdirs::data()) - dirSize(accountdirs::telegram(false))
                - dirSize(accountdirs::session(false));
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, kept] {
            if (!self)
                return;
            self->m_kept = kept;
            self->end();
        }, Qt::QueuedConnection);
    });
}
