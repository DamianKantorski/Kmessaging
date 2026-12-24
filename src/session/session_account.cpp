// The account: libsession's client on its database, the account in it (new
// or restored), the network, logging out.
#include "session_p.h"

#include "keywallet.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

using namespace Qt::StringLiterals;
using namespace sess;

namespace {

const QString kKeyFor = u"session"_s;

// the key in its file, or empty
QByteArray readKeyFile(const QString &dir)
{
    QFile f(dir + u"/database.key"_s);
    const QByteArray k = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    return k.size() == 32 ? k : QByteArray();
}

bool writeKeyFile(const QString &dir, const QByteArray &key)
{
    QFile out(dir + u"/database.key"_s);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const bool written = out.write(key) == key.size() && out.flush();
    out.close();
    return written && readKeyFile(dir) == key;
}

// the database's key: 32 random bytes in a file only we read, made once
QByteArray databaseKey(const QString &dir)
{
    QByteArray k = readKeyFile(dir);
    if (k.isEmpty()) {
        k = KeyWallet::newKey();
        writeKeyFile(dir, k);
    }
    return k;
}

// libsession's log into ours, once a process; from its threads (Qt's
// logging takes it from any)
void routeLibraryLog()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    session::add_logger([](std::string_view msg, std::string_view cat, session::LogLevel level) {
        const QString line = qs(cat) + u": "_s + qs(msg).trimmed();
        if (level >= session::LogLevel::warn)
            qCWarning(lcSessionLib).noquote() << line;
        else if (level >= session::LogLevel::info)
            qCInfo(lcSessionLib).noquote() << line;
        else
            qCDebug(lcSessionLib).noquote() << line;
    });
    session::logger_reset_level(lcSessionLib().isDebugEnabled() ? session::LogLevel::debug
                                                                : session::LogLevel::warn);
}

QString cacheDir(const QString &name)
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u'/' + name;
}

} // namespace

// ---------------------------------------------------------------- Impl

QString SessionClient::Impl::convoName(const QString &id) const
{
    const sc::AnyConversation *c = convo(id);
    if (!c || c->display_name().empty())
        return shortId(id);
    return qs(c->display_name());
}

QString SessionClient::Impl::filePath(qint64 message, const sc::Attachment &a) const
{
    QString name = a.filename ? qs(*a.filename) : QString();
    name.remove(QRegularExpression(u"[/\\\\]"_s));
    if (name.isEmpty()) {
        const QMimeType t = QMimeDatabase().mimeTypeForName(a.content_type ? qs(*a.content_type) : QString());
        name = u"file"_s + (t.isValid() && !t.preferredSuffix().isEmpty() ? u'.' + t.preferredSuffix() : QString());
    }
    return filesDir + u'/' + QString::number(message) + u'-' + QString::number(a.index) + u'-' + name;
}

QString SessionClient::Impl::picturePath(const QString &convo, const std::string &url) const
{
    const QByteArray h = QCryptographicHash::hash(QByteArray::fromStdString(url), QCryptographicHash::Sha1).toHex();
    return filesDir + u"/picture-"_s + convo + u'-' + QString::fromLatin1(h.left(12)) + u".png"_s;
}

// ---------------------------------------------------------------- life

SessionClient::SessionClient(QObject *parent)
    : Service(parent)
    , d(std::make_unique<Impl>())
{
    s_self = this;
    m_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/session"_s;
    d->filesDir = cacheDir(u"session-files"_s);
    if (KeyWallet *w = KeyWallet::instance())
        connect(w, &KeyWallet::enabledChanged, this, &SessionClient::applyKeyPolicy);
    // after the event loop starts: opening runs the database's migrations
    QTimer::singleShot(0, this, &SessionClient::openClient);
}

SessionClient::~SessionClient()
{
    closeClient();
    if (s_self == this)
        s_self = nullptr;
}

void SessionClient::openClient()
{
    if (d->client || m_keyBusy)
        return;
    routeLibraryLog();
    QDir().mkpath(m_dir);
    QFile::setPermissions(m_dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QDir().mkpath(d->filesDir);
    const QString entry = KeyWallet::entryOf(m_dir);
    if (entry.isEmpty()) {
        setKeyState(false, false);
        openWith(databaseKey(m_dir));
        applyKeyPolicy();
        return;
    }
    // never a new key here: the account's database has the wallet's
    KeyWallet *w = KeyWallet::instance();
    if (!w) {
        setKeyState(true, true);
        return;
    }
    m_keyBusy = true;
    setBusy(true);
    const int round = m_keyRound;
    w->read(entry, [this, round](KeyWallet::Status s, const QByteArray &key) {
        if (round != m_keyRound)
            return;
        m_keyBusy = false;
        setBusy(false);
        if (s != KeyWallet::Found || key.size() != 32) {
            setError(s == KeyWallet::Failed
                         ? tr("The key of Session's database is in the wallet, and the wallet could not be opened.")
                         : tr("The wallet has no key that opens Session's database."));
            setKeyState(true, true);
            return;
        }
        setKeyState(true, false);
        openWith(key);
        // a file a move cut short left, or one an older version made when it
        // found none
        if (d->client)
            QFile::remove(m_dir + u"/database.key"_s);
        applyKeyPolicy();
    });
}

void SessionClient::setKeyState(bool inWallet, bool locked)
{
    if (m_keyInWallet == inWallet && m_locked == locked)
        return;
    m_keyInWallet = inWallet;
    m_locked = locked;
    Q_EMIT keyChanged();
}

void SessionClient::retryKey()
{
    if (!m_locked)
        return;
    setError({});
    setKeyState(true, false);
    openClient();
}

void SessionClient::startOver()
{
    if (!m_locked)
        return;
    // kept, not deleted: the wallet may come back
    if (!QDir().rename(m_dir, m_dir + u".locked-"_s + QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss"_s))) {
        setError(tr("Session's database could not be moved aside."));
        return;
    }
    ++m_keyRound;
    setError({});
    setKeyState(false, false);
    openClient();
}

void SessionClient::applyKeyPolicy()
{
    KeyWallet *w = KeyWallet::instance();
    // (a database that did not open keeps its key where it is)
    if (!w || !d->client || m_keyBusy || w->enabled() == m_keyInWallet)
        return;
    m_keyBusy = true;
    const int round = m_keyRound;
    const auto end = [this, w](const QString &error) {
        m_keyBusy = false;
        if (!error.isEmpty())
            w->setError(error);
        else
            applyKeyPolicy(); // the switch may have been turned back meanwhile
    };
    // the key stays the same, only its place changes; the old place is
    // emptied after the new one was read back
    if (w->enabled()) {
        const QByteArray key = readKeyFile(m_dir);
        if (key.isEmpty()) {
            end(tr("The file with Session's key could not be read."));
            return;
        }
        const QString entry = KeyWallet::newEntry(kKeyFor);
        w->store(entry, key, [this, w, entry, round, end](bool ok) {
            if (round != m_keyRound) {
                if (ok)
                    w->remove(entry);
                return;
            }
            if (!ok || !KeyWallet::setEntry(m_dir, entry)) {
                end(tr("The wallet did not take Session's key."));
                return;
            }
            QFile::remove(m_dir + u"/database.key"_s);
            setKeyState(true, false);
            end({});
        });
        return;
    }
    const QString entry = KeyWallet::entryOf(m_dir);
    w->read(entry, [this, w, entry, round, end](KeyWallet::Status s, const QByteArray &key) {
        if (round != m_keyRound)
            return;
        if (s != KeyWallet::Found || key.size() != 32 || !writeKeyFile(m_dir, key)
            || !KeyWallet::setEntry(m_dir, {})) {
            end(tr("Session's key could not be taken back from the wallet; it stays there."));
            return;
        }
        w->remove(entry);
        setKeyState(false, false);
        end({});
    });
}

void SessionClient::openWith(const QByteArray &key)
{
    // every handler on our thread: libsession runs them through this
    QPointer<SessionClient> self(this);
    sc::dispatcher dispatch = [self](std::function<void()> f) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, f = std::move(f)] {
            if (self)
                f();
        }, Qt::QueuedConnection);
    };

    try {
        const auto *k = reinterpret_cast<const std::byte *>(key.constData());
        d->client = std::make_unique<sc::Client>(
            std::filesystem::path(sd(m_dir + u"/session.db"_s)), makeCallbacks(), std::move(dispatch),
            session::sqlite::raw_key{std::span<const std::byte, 32>(k, 32)}, session::core::defer_account{});
    } catch (const std::exception &e) {
        qCWarning(lcSession) << "cannot open the account:" << e.what();
        setError(tr("Session's database could not be opened: %1").arg(QString::fromUtf8(e.what())));
        return;
    }
    d->client->set_cache_dir(std::filesystem::path(sd(cacheDir(u"session-cache"_s))));
    if (d->client->core.globals.have_account())
        accountReady();
}

void SessionClient::closeClient()
{
    // libsession stops its loops and drops what it was doing
    d->client.reset();
    d->convos.clear();
    d->fetching.clear();
    d->pictures.clear();
    m_chatsLoaded = false;
}

void SessionClient::accountReady()
{
    m_sessionId = qs(d->client->core.globals.session_id_hex());
    qCInfo(lcSession) << "account" << m_sessionId;
    m_ready = true;
    setBusy(false);
    setError({});
    // after the error is cleared: the network's own stays on show
    startNetwork();

    d->client->display_name([this](session::Expected<std::string> n) {
        if (n && qs(*n) != m_displayName) {
            m_displayName = qs(*n);
            Q_EMIT displayNameChanged();
        }
    });
    loadConversations();

    Q_EMIT readyChanged();
    Q_EMIT serviceConnectedChanged();
    for (Sub &s : m_subs)
        if (s.kind == "self"_L1)
            sendSelf(s);
}

void SessionClient::startNetwork()
{
    try {
        namespace opt = session::network::opt;
        const QString cache = cacheDir(u"session-network"_s);
        QDir().mkpath(cache);
        // mainnet with its seed nodes: without them nothing is ever found
        auto &net = d->client->core.make_network(opt::netid::mainnet(),
                                                 opt::cache_directory{std::filesystem::path(sd(cache))});
        QPointer<SessionClient> self(this);
        net.on_status_changed = [self](session::network::ConnectionStatus st) {
            QMetaObject::invokeMethod(QCoreApplication::instance(), [self, st] {
                if (!self)
                    return;
                static const char *names[] = {"unknown", "connecting", "connected", "disconnected"};
                qCInfo(lcSession) << "network:" << names[std::clamp(int(st), 0, 3)];
                self->setOnline(st == session::network::ConnectionStatus::connected);
            }, Qt::QueuedConnection);
        };
    } catch (const std::exception &e) {
        qCWarning(lcSession) << "no network:" << e.what();
        setError(tr("Session's network could not be started: %1").arg(QString::fromUtf8(e.what())));
    }
}

void SessionClient::loadConversations()
{
    // both lists, then the views
    d->client->conversations([this](session::Expected<std::vector<sc::AnyConversation>> list) {
        qCDebug(lcSession) << "conversations:" << (list ? int(list->size()) : -1);
        if (!list) {
            setError(errorText(list.error()));
            return;
        }
        for (auto &c : *list) {
            const QString id = qs(c.id().to_string());
            d->convos.insert_or_assign(id, std::move(c));
        }
        d->client->message_requests([this](session::Expected<std::vector<sc::AnyConversation>> reqs) {
            if (reqs)
                for (auto &c : *reqs) {
                    const QString id = qs(c.id().to_string());
                    d->convos.insert_or_assign(id, std::move(c));
                }
            m_chatsLoaded = true;
            for (Sub &s : m_subs) {
                if (s.kind == "chats"_L1)
                    fullChats(s);
                else if (s.kind == "chat"_L1)
                    sendChat(s);
            }
            recountUnread();
        });
    });
}

// ---------------------------------------------------------------- the account

void SessionClient::createAccount(const QString &displayName)
{
    if (!d->client || m_ready || m_busy)
        return;
    setBusy(true);
    setError({});
    const QString name = displayName.trimmed();
    d->client->core.globals.create_account([this, name](session::Expected<void> r) {
        if (!r) {
            setBusy(false);
            setError(errorText(r.error()));
            return;
        }
        accountReady();
        if (!name.isEmpty())
            setDisplayName(name);
    });
}

void SessionClient::restoreAccount(const QString &words)
{
    if (!d->client || m_ready || m_busy)
        return;
    const QStringList list = words.simplified().toLower().split(u' ', Qt::SkipEmptyParts);
    std::vector<std::string> storage;
    for (const QString &w : list)
        storage.push_back(sd(w));
    std::vector<std::string_view> views(storage.begin(), storage.end());
    std::optional<session::core::predefined_seed> seed;
    try {
        seed.emplace(std::span<const std::string_view>(views));
    } catch (const std::exception &) {
        setError(tr("That is not a recovery password: it is 13 words, as Session shows them"));
        return;
    }
    setBusy(true);
    setError({});
    d->client->core.globals.restore_account(std::move(*seed), [this](session::Expected<void> r) {
        if (!r) {
            setBusy(false);
            setError(errorText(r.error()));
            return;
        }
        accountReady();
    });
}

QString SessionClient::recoveryPassword()
{
    if (!d->client || !m_ready)
        return {};
    try {
        auto m = d->client->core.globals.seed_mnemonic();
        QStringList words;
        for (std::string_view w : m.open())
            words << qs(w);
        return words.join(u' ');
    } catch (const std::exception &e) {
        qCWarning(lcSession) << "no recovery password:" << e.what();
        return {};
    }
}

void SessionClient::setDisplayName(const QString &name)
{
    if (!d->client || !m_ready)
        return;
    const QString trimmed = name.trimmed();
    d->client->set_display_name(sd(trimmed), [this, trimmed](session::Expected<void> r) {
        if (!r) {
            setError(errorText(r.error()));
            return;
        }
        m_displayName = trimmed;
        Q_EMIT displayNameChanged();
        for (Sub &s : m_subs)
            if (s.kind == "self"_L1)
                sendSelf(s);
    });
}

void SessionClient::logout()
{
    closeClient();
    ++m_keyRound;
    m_keyBusy = false;
    if (const QString entry = KeyWallet::entryOf(m_dir); !entry.isEmpty() && KeyWallet::instance())
        KeyWallet::instance()->remove(entry);
    // the database and what came with it; the files fetched for it too
    QDir(m_dir).removeRecursively();
    QDir(d->filesDir).removeRecursively();
    QDir(cacheDir(u"session-cache"_s)).removeRecursively();
    m_ready = false;
    m_sessionId.clear();
    m_displayName.clear();
    m_notified.clear();
    setOnline(false);
    Q_EMIT readyChanged();
    Q_EMIT serviceConnectedChanged();
    Q_EMIT displayNameChanged();
    for (Sub &s : m_subs) {
        v2::ViewUpdate u;
        u.set_reset(true);
        u.mutable_ready();
        emitUpdate(s, u);
    }
    recountUnread();
    openClient();
}
