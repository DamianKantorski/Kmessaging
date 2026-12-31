#include "accountdirs.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QStandardPaths>

Q_LOGGING_CATEGORY(lcAccounts, "kmessaging.accounts", QtInfoMsg)

using namespace Qt::StringLiterals;

namespace {
const QString kTelegramDb = u"db/td.binlog"_s;
const QString kSessionDb = u"session.db"_s;

QString noteFile(const QString &dir) { return dir + u"/account"_s; }

QString workspaceFile(bool dev)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/kmessaging/"_s
        + accountdirs::workspace(dev) + u".conf"_s;
}
}

namespace accountdirs {

QString data(bool dev)
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + (dev ? u"-dev"_s : QString());
}

QString bridged(const QString &name)
{
#ifdef Q_OS_ANDROID
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u'/' + name;
#else
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u'/' + name;
#endif
}

QString telegram(bool dev) { return data(dev) + u"/telegram"_s; }
QString session(bool dev) { return data(dev) + u"/session"_s; }

QString sessionCache(const QString &name, bool dev)
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u'/' + name
        + (dev ? u"-dev"_s : QString());
}

QString workspace(bool dev) { return dev ? u"workspace-dev"_s : u"workspace"_s; }

Account account(const QString &dir, const QString &database)
{
    if (!QFileInfo::exists(dir + u'/' + database))
        return Account::None;
    QFile f(noteFile(dir));
    if (!f.open(QIODevice::ReadOnly))
        return Account::Unknown;
    return f.read(8).trimmed() == "yes" ? Account::There : Account::None;
}

void note(const QString &dir, bool there)
{
    QFile f(noteFile(dir));
    if (QDir().mkpath(dir) && f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(there ? "yes\n" : "no\n");
}

bool move(const QString &from, const QString &to, const QString &database, const QString &stamp)
{
    const Account theirs = account(from, database);
    if (theirs == Account::None || (theirs == Account::Unknown && account(to, database) == Account::There))
        return false;
    const QString aside = to + u".before-"_s + stamp;
    const bool had = QFileInfo::exists(to);
    if (!QDir().mkpath(QFileInfo(to).path()) || (had && !QDir().rename(to, aside))) {
        qCWarning(lcAccounts) << "could not move" << to << "aside";
        return false;
    }
    if (!QDir().rename(from, to)) {
        qCWarning(lcAccounts) << "could not move" << from << "to" << to;
        if (had)
            QDir().rename(aside, to);
        return false;
    }
    qCInfo(lcAccounts) << "moved" << from << "to" << to << (had ? "and kept " + aside : QString());
    return true;
}

void moveAll(bool fromDev, const QString &stamp)
{
    const bool tg = move(telegram(fromDev), telegram(!fromDev), kTelegramDb, stamp);
    const bool se = move(session(fromDev), session(!fromDev), kSessionDb, stamp);
    if (se) {
        // what it fetched goes with its database: the network may not have
        // it any more
        for (const QString &name : {u"session-files"_s, u"session-cache"_s}) {
            QDir(sessionCache(name, !fromDev)).removeRecursively();
            QDir().rename(sessionCache(name, fromDev), sessionCache(name, !fromDev));
        }
    }
    if ((tg || se) && QFileInfo::exists(workspaceFile(fromDev))) {
        const QString to = workspaceFile(!fromDev);
        if (!QFileInfo::exists(to) || QFile::rename(to, to + u".before-"_s + stamp))
            QFile::rename(workspaceFile(fromDev), to);
    }
}

bool any(bool dev)
{
    return account(telegram(dev), kTelegramDb) != Account::None || account(session(dev), kSessionDb) != Account::None;
}

} // namespace accountdirs
