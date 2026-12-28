// What a dying app leaves, and that the process waiting for it notices. This
// program plays the app too: started with a way to end, and with --crashed,
// as crashwatch starts the window.
#include "crashwatch.h"

#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

#include <csignal>
#include <cstdlib>
#include <sys/resource.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

class TestCrashWatch : public QObject
{
    Q_OBJECT

    QTemporaryDir m_state;

    QByteArray read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }

    // ends that way; whether the window came
    bool end(const QString &way)
    {
        QFile::remove(crashwatch::file());
        QFile::remove(crashwatch::file() + u".window"_s);
        QProcess app;
        app.setProcessChannelMode(QProcess::ForwardedChannels);
        app.start(QCoreApplication::applicationFilePath(), {u"--die"_s, way});
        // (its output stays open as long as the waiting process is there)
        if (!app.waitForFinished(20000))
            return false;
        return QTest::qWaitFor([this] { return QFile::exists(crashwatch::file() + u".window"_s); }, way.startsWith('q') || way == "kill"_L1 ? 700 : 10000);
    }

private Q_SLOTS:
    void initTestCase()
    {
        qputenv("XDG_STATE_HOME", m_state.path().toUtf8());
        QVERIFY(crashwatch::file().startsWith(m_state.path()));
    }

    void faultIsShown()
    {
        QVERIFY(end(u"fault"_s));
        const QByteArray said = read(crashwatch::file());
        QVERIFY2(said.startsWith("SIGSEGV at 0x10 in thread "), said);
        // the stack: this program is in it, not only the handler's libc
        QVERIFY2(said.count("tst_crashwatch") >= 2, said);
    }

    void abortIsShown()
    {
        QVERIFY(end(u"abort"_s));
        QVERIFY(read(crashwatch::file()).startsWith("SIGABRT in thread "));
    }

    // Go writes its own reason and aborts: kept as it is
    void goSaysItself()
    {
        QVERIFY(end(u"go"_s));
        QCOMPARE(read(crashwatch::file()), QByteArray("panic: x\n"));
    }

    void quitAndKillAreNot()
    {
        QVERIFY(!end(u"quit"_s));
        QVERIFY(!end(u"kill"_s));
        QCOMPARE(read(crashwatch::file()), QByteArray());
    }

    // after finished() a fault is no crash to show
    void faultWhileClosing()
    {
        QVERIFY(!end(u"quit-fault"_s));
    }

    void unseenIsToldOnce()
    {
        QVERIFY(end(u"abort"_s));
        crashwatch::setSeen();
        QCOMPARE(read(crashwatch::file()), QByteArray());
        QVERIFY(read(crashwatch::seenFile()).startsWith("SIGABRT"));
        QVERIFY(!crashwatch::takeUnseen());
    }
};

static int die(const QByteArray &way)
{
    const rlimit none{0, 0};
    setrlimit(RLIMIT_CORE, &none);
    crashwatch::watch();
    if (way == "quit-fault")
        crashwatch::finished();
    if (way.endsWith("fault"))
        *reinterpret_cast<volatile int *>(uintptr_t(0x10)) = 1;
    if (way == "go") {
        QFile f(crashwatch::file());
        if (f.open(QIODevice::Append))
            f.write("panic: x\n");
        f.close();
        std::abort();
    }
    if (way == "abort")
        std::abort();
    if (way == "kill")
        raise(SIGKILL);
    crashwatch::finished();
    return 0;
}

int main(int argc, char **argv)
{
    const bool app = argc > 1 && (!qstrcmp(argv[1], "--die") || !qstrcmp(argv[1], "--crashed"));
    if (app) {
        if (!crashwatch::start(argc, argv))
            return 0;
        if (crashwatch::isWindow()) {
            QFile f(crashwatch::file() + u".window"_s);
            return f.open(QIODevice::WriteOnly) ? 0 : 1;
        }
        return die(argv[2]);
    }
    QCoreApplication a(argc, argv);
    TestCrashWatch t;
    return QTest::qExec(&t, argc, argv);
}
#include "tst_crashwatch.moc"
