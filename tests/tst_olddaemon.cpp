// The bridge daemon of 0.9, still running after an update, is stopped before
// the bridge in the app opens the same data.
#include "olddaemon.h"

#include <QElapsedTimer>
#include <QLoggingCategory>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

Q_LOGGING_CATEGORY(lcBridge, "kmessaging.bridge", QtWarningMsg)

class TestOldDaemon : public QObject
{
    Q_OBJECT

    // a name nothing else has
    const QString m_name = QStringLiteral("km-test-%1-bridged").arg(QCoreApplication::applicationPid());

private Q_SLOTS:
    void stopsOnlyThatOne()
    {
        QTemporaryDir dir;
        const QString program = dir.filePath(m_name), other = dir.filePath(m_name + QStringLiteral("-other"));
        const QString sleep = QStandardPaths::findExecutable(QStringLiteral("sleep"));
        // (a program goes by the name it was started under)
        QVERIFY(QFile::link(sleep, program) && QFile::link(sleep, other));
        QProcess old, apart;
        old.start(program, {QStringLiteral("60")});
        apart.start(other, {QStringLiteral("60")});
        if (!old.waitForStarted() || !apart.waitForStarted() || apart.waitForFinished(200))
            QSKIP("sleep does not run under another name here");
        olddaemon::stop(m_name);
        QVERIFY(old.waitForFinished(1000));
        QCOMPARE(old.exitStatus(), QProcess::CrashExit); // (SIGTERM)
        QCOMPARE(apart.state(), QProcess::Running);
        apart.kill();
        apart.waitForFinished();
    }

    void nothingToStopIsQuick()
    {
        QElapsedTimer t;
        t.start();
        olddaemon::stop(m_name);
        QVERIFY(t.elapsed() < 1000);
    }

    // turned on at login by hand, its service went with the update
    void danglingServiceLink()
    {
        QTemporaryDir config;
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        const QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
            + QStringLiteral("/systemd/user/default.target.wants");
        QVERIFY(QDir().mkpath(folder));
        const QString gone = folder + u'/' + m_name + QStringLiteral(".service");
        QVERIFY(QFile::link(QStringLiteral("/nonexistent/x.service"), gone));
        olddaemon::stop(m_name);
        QVERIFY(!QFileInfo(gone).isSymLink());
        // one that is there is somebody's own
        QVERIFY(QFile::link(QStringLiteral("/dev/null"), gone));
        olddaemon::stop(m_name);
        QVERIFY(QFileInfo(gone).isSymLink());
    }
};

QTEST_GUILESS_MAIN(TestOldDaemon)
#include "tst_olddaemon.moc"
