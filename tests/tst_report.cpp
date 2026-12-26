// What a problem report hides, what it keeps, and that only the key opens it
#include "report/redact.h"
#include "report/seal.h"

#include <QDir>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

class TestReport : public QObject
{
    Q_OBJECT
    const Redactor r{QByteArray("test")};

private Q_SLOTS:
    void hides_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("secret");
        const auto row = [](const char *name, const QString &line, const QString &secret) { QTest::newRow(name) << line << secret; };
        row("phone", u"login +12025550143 ok"_s, u"2025550143"_s);
        row("phone with spaces", u"call +1 202 555 0143 now"_s, u"555"_s);
        row("WhatsApp id", u"id=12025550143@s.whatsapp.net"_s, u"12025550143"_s);
        row("WhatsApp device", u"jid 12025550143:12@s.whatsapp.net"_s, u"12025550143"_s);
        row("lid", u"portal_id=12025550143@lid"_s, u"12025550143"_s);
        row("number after a colon", u"{\"thread\":10001234567890}"_s, u"10001234567890"_s);
        row("number with a dot after", u"to 12025550143."_s, u"12025550143"_s);
        row("uuid", u"PNI:0b7f2c3e-1111-4222-8333-444455556666"_s, u"0b7f2c3e"_s);
        row("mail", u"from someone@example.com"_s, u"someone"_s);
        row("name", u"INF x name=\"Jane \\\"J\\\" Doe\" network=signal"_s, u"Doe"_s);
        row("json name", u"{\"display_name\":\"Jane Doe\",\"a\":1}"_s, u"Jane"_s);
        row("body", u"body: \"see you at 8\""_s, u"see you"_s);
        row("url", u"get https://cdn.example.com/a/b?token=abc"_s, u"token"_s);
        row("signal link", u"sgnl://linkdevice?uuid=x&pub_key=y"_s, u"linkdevice"_s);
        row("token", u"x EAAGm0PX4ZCpsBAKZCZBq7wZDZD0123 y"_s, u"EAAGm0"_s);
        row("base64", u"k 9sGh2/Kd81LmQpXz7/aB3dEfGh1JkLmN0= y"_s, u"Kd81"_s);
        row("room", u"room !abcDEFghiJKL:kmessaging"_s, u"abcDEF"_s);
        row("home", u"open "_s + QDir::homePath() + u"/x.db"_s, QDir::homePath());
    }
    void hides()
    {
        QFETCH(QString, line);
        QFETCH(QString, secret);
        const QString out = r.line(line);
        QVERIFY2(!out.contains(secret), qPrintable(out));
        QVERIFY(out != line);
    }

    void keeps_data()
    {
        QTest::addColumn<QString>("line");
        for (const QString &l : {u"2026-12-26 16:39:01.123 WRN kmessaging.bridge: Bridge started network=signal"_s,
                                 u"file:///usr/lib/qt6/qml/org/kde/kirigami/primitives/Icon.qml:12"_s.mid(7),
                                 u"qrc:/qt/qml/Kmessaging/qml/SettingsWindow.qml:1793: TypeError"_s,
                                 u"  #03 Qt6Core.dll+0x1a2b3c"_s, u"[h264 @ 0x7f12345678c0] failed"_s, u"Qt 6.11.2, kmessaging-dev 0.9.0"_s,
                                 u"connect 127.0.0.1:8080 failed: timeout"_s})
            QTest::newRow(qPrintable(l.left(40))) << l;
    }
    void keeps()
    {
        QFETCH(QString, line);
        QCOMPARE(r.line(line), line);
    }

    void sameNameInOneReportOnly()
    {
        const QString a = r.line(u"12025550143"_s);
        QCOMPARE(r.line(u"+1 202 555 0143"_s), a);
        QVERIFY(r.line(u"12025550144"_s) != a);
        QVERIFY(Redactor().line(u"12025550143"_s) != Redactor().line(u"12025550143"_s));
    }

    void sealed()
    {
        const QString openssl = QStandardPaths::findExecutable(u"openssl"_s);
        if (openssl.isEmpty())
            QSKIP("no openssl program");
        QTemporaryDir dir;
        const auto run = [&](const QStringList &args) {
            QProcess p;
            p.setWorkingDirectory(dir.path());
            p.start(openssl, args);
            return p.waitForFinished() && p.exitCode() == 0;
        };
        const auto read = [&](const QString &name) {
            QFile f(dir.filePath(name));
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        for (const QString &k : {u"a"_s, u"b"_s})
            QVERIFY(run({u"req"_s, u"-x509"_s, u"-newkey"_s, u"rsa:2048"_s, u"-nodes"_s, u"-subj"_s, u"/CN=t"_s,
                         u"-keyout"_s, k + u".key"_s, u"-out"_s, k + u".pem"_s}));
        QByteArray data("top secret\r\n\0 binary", 20);
        data += QByteArray(300000, 'x');
        QString error;
        const QByteArray out = seal(data, read(u"a.pem"_s), &error);
        QVERIFY2(!out.isEmpty(), qPrintable(error));
        QVERIFY(out.startsWith("-----BEGIN CMS-----") && !out.contains("top secret"));
        QFile f(dir.filePath(u"r.txt"_s));
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(out) == out.size());
        f.close();
        const auto open = [&](const QString &key) {
            return run({u"cms"_s, u"-decrypt"_s, u"-binary"_s, u"-inform"_s, u"PEM"_s, u"-in"_s, u"r.txt"_s,
                        u"-inkey"_s, key, u"-out"_s, key + u".out"_s});
        };
        QVERIFY(open(u"a.key"_s));
        QCOMPARE(read(u"a.key.out"_s), data);
        QVERIFY(!open(u"b.key"_s) || read(u"b.key.out"_s) != data);
        QVERIFY(seal(data, "nonsense", &error).isEmpty() && !error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestReport)
#include "tst_report.moc"
