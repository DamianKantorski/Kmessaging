#include "accountdirs.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTest>

using namespace Qt::StringLiterals;
using accountdirs::Account;

class TestAccountDirs : public QObject
{
    Q_OBJECT

    static void write(const QString &path, const QByteArray &text)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(text);
    }
    static QByteArray read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : "(none)";
    }
    static QString workspaceFile(bool dev)
    {
        return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/kmessaging/"_s
            + accountdirs::workspace(dev) + u".conf"_s;
    }
    // a flavour that was used: databases are there with or without an account
    static void used(bool dev, const QByteArray &text)
    {
        write(accountdirs::telegram(dev) + u"/db/td.binlog"_s, text);
        write(accountdirs::session(dev) + u"/session.db"_s, text);
        write(accountdirs::sessionCache(u"session-files"_s, dev) + u"/1-0-a.jpg"_s, text);
        write(workspaceFile(dev), text);
    }

private Q_SLOTS:
    void init()
    {
        // (~/.qttest, not the user's)
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setApplicationName(u"kmessaging"_s);
        QVERIFY(accountdirs::data(false).contains(u"qttest"_s));
        for (bool dev : {false, true})
            QDir(accountdirs::data(dev)).removeRecursively();
        QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).removeRecursively();
        QDir(QFileInfo(workspaceFile(false)).path()).removeRecursively();
    }
    void cleanupTestCase() { init(); }

    void apart()
    {
        // the stable one's stay where 0.6.4 has them
        QCOMPARE(accountdirs::data(false), QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
        QVERIFY(accountdirs::telegram(true) != accountdirs::telegram(false));
        QVERIFY(accountdirs::session(true) != accountdirs::session(false));
        QVERIFY(accountdirs::sessionCache(u"session-files"_s, true)
                != accountdirs::sessionCache(u"session-files"_s, false));
        QVERIFY(accountdirs::workspace(true) != accountdirs::workspace(false));
    }

    void accountNote()
    {
        const QString dir = accountdirs::session(true);
        QCOMPARE(accountdirs::account(dir, u"session.db"_s), Account::None);
        write(dir + u"/session.db"_s, "x");
        QCOMPARE(accountdirs::account(dir, u"session.db"_s), Account::Unknown);
        accountdirs::note(dir, false);
        QCOMPARE(accountdirs::account(dir, u"session.db"_s), Account::None);
        accountdirs::note(dir, true);
        QCOMPARE(accountdirs::account(dir, u"session.db"_s), Account::There);
        QVERIFY(accountdirs::any(true));
        QVERIFY(!accountdirs::any(false));
    }

    void movesAndKeepsAside()
    {
        used(true, "dev");
        used(false, "stable");
        for (const QString &d : {accountdirs::telegram(true), accountdirs::session(true),
                                 accountdirs::telegram(false), accountdirs::session(false)})
            accountdirs::note(d, true);
        accountdirs::moveAll(true, u"now"_s);
        QCOMPARE(read(accountdirs::telegram(false) + u"/db/td.binlog"_s), "dev");
        QCOMPARE(read(accountdirs::session(false) + u"/session.db"_s), "dev");
        QCOMPARE(read(accountdirs::sessionCache(u"session-files"_s, false) + u"/1-0-a.jpg"_s), "dev");
        QCOMPARE(read(workspaceFile(false)), "dev");
        QCOMPARE(read(accountdirs::telegram(false) + u".before-now/db/td.binlog"_s), "stable");
        QCOMPARE(read(accountdirs::session(false) + u".before-now/session.db"_s), "stable");
        QVERIFY(!accountdirs::any(true));
    }

    // dev was run, never logged in: the stable accounts stay, also those of
    // 0.6.4, which made no note
    void anEmptyOneReplacesNothing()
    {
        used(true, "dev");
        used(false, "stable");
        accountdirs::note(accountdirs::telegram(true), false);
        accountdirs::note(accountdirs::session(true), false);
        accountdirs::moveAll(true, u"now"_s);
        QCOMPARE(read(accountdirs::telegram(false) + u"/db/td.binlog"_s), "stable");
        QCOMPARE(read(accountdirs::session(false) + u"/session.db"_s), "stable");
        QCOMPARE(read(accountdirs::sessionCache(u"session-files"_s, false) + u"/1-0-a.jpg"_s), "stable");
        QCOMPARE(read(workspaceFile(false)), "stable");
    }

    void unknownYieldsToAKnownAccount()
    {
        used(false, "0.6.4");
        accountdirs::moveAll(false, u"now"_s); // nothing there: moved
        QCOMPARE(read(accountdirs::telegram(true) + u"/db/td.binlog"_s), "0.6.4");
        used(false, "again");
        accountdirs::note(accountdirs::telegram(true), true);
        accountdirs::moveAll(false, u"later"_s);
        QCOMPARE(read(accountdirs::telegram(true) + u"/db/td.binlog"_s), "0.6.4");
        QCOMPARE(read(accountdirs::telegram(false) + u"/db/td.binlog"_s), "again");
    }
};

QTEST_GUILESS_MAIN(TestAccountDirs)
#include "tst_accountdirs.moc"
