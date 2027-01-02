// What a stranger can send, and what must not get out: links, redirects,
// archives, updates, and the secrets in a report. One file for what was wrong
// once or would hurt most; the rest is beside each part's own tests
// (tst_linkpreviews, tst_zip, tst_folderupdate, tst_updatesig, tst_report).
#include "linkpreviews.h"
#include "openable.h"
#include "report/redact.h"
#include "update/folderupdate.h"
#include "updatesig.h"
#include "zip.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <openssl/evp.h>

#include <memory>

using namespace Qt::StringLiterals;

// every request goes here and nowhere else (the names are .invalid too): what
// was asked, and an answer for it
class Proxy : public QTcpServer
{
public:
    QHash<QString, QByteArray> answers;
    QStringList asked;

    Proxy()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *s = nextPendingConnection();
            connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            connect(s, &QTcpSocket::readyRead, s, [this, s] {
                if (!s->canReadLine())
                    return;
                const QString url = QString::fromLatin1(s->readLine().split(' ').value(1));
                s->readAll();
                asked << url;
                s->write(answers.value(url, "HTTP/1.1 404 No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"));
                s->disconnectFromHost();
            });
        });
    }
    static QByteArray page(const QByteArray &body)
    {
        return "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
    }
    static QByteArray redirect(const QByteArray &to)
    {
        return "HTTP/1.1 302 Found\r\nLocation: " + to + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    }
};

class TestSecurityRegression : public QObject
{
    Q_OBJECT

    Proxy m_proxy;
    const Redactor m_redactor{QByteArray("test")};

    QVariantMap previewOf(const QString &url)
    {
        LinkPreviews p;
        QSignalSpy ready(&p, &LinkPreviews::previewReady);
        (void)p.forText(url, 2);
        if (ready.isEmpty() && !ready.wait(10000))
            return {{u"title"_s, u"(no answer)"_s}};
        return p.forText(url, 2);
    }
    // RFC 8032's first test key, as in tst_updatesig
    static std::string sign(const std::string &text)
    {
        const QByteArray secret = QByteArray::fromHex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60");
        std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(
            EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, nullptr, reinterpret_cast<const unsigned char *>(secret.constData()), 32), EVP_PKEY_free);
        std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
        QByteArray sig(64, '\0');
        size_t len = 64;
        if (!key || EVP_DigestSignInit(ctx.get(), nullptr, nullptr, nullptr, key.get()) != 1
            || EVP_DigestSign(ctx.get(), reinterpret_cast<unsigned char *>(sig.data()), &len,
                              reinterpret_cast<const unsigned char *>(text.data()), text.size()) != 1)
            return {};
        return sig.toBase64().toStdString();
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).removeRecursively();
        QVERIFY(m_proxy.listen(QHostAddress::LocalHost));
        qputenv("http_proxy", "http://127.0.0.1:" + QByteArray::number(m_proxy.serverPort()));
        qunsetenv("no_proxy");
        qunsetenv("NO_PROXY");
    }
    void init()
    {
        m_proxy.asked.clear();
        m_proxy.answers.clear();
    }
    void cleanupTestCase() { QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).removeRecursively(); }

    // ---- secrets in a report

    void secrets_data()
    {
        QTest::addColumn<QString>("line");
        const auto row = [](const char *name, const QString &line) { QTest::newRow(name) << line; };
        row("cookie header", u"> Cookie: datr=abc; c_user=1; xs=SECRET; sb=x"_s);
        row("cookie header, last pair", u"cookie: a=1; b=2; sb=SECRET"_s);
        row("set-cookie", u"< Set-Cookie: sessionid=SECRET; Path=/; HttpOnly"_s);
        row("curl", u"curl 'https://x.com' -H 'cookie: a=1; xs=SECRET' -v"_s);
        row("one cookie", u"got sessionid=SECRET from page"_s);
        row("json cookies", u"{\"cookies\":{\"xs\":\"SECRET\",\"b\":\"SECRET\"}}"_s);
        row("bearer", u"Authorization: Bearer SECRET"_s);
        row("bearer alone", u"sending Bearer SECRET to host"_s);
        row("basic", u"authorization: Basic SECRET=="_s);
        row("proxy", u"Proxy-Authorization: Basic SECRET"_s);
        row("authorization in json", u"{\"Authorization\":\"Bearer SECRET\"}"_s);
        row("access token", u"access_token=SECRET"_s);
        row("refresh token in json", u"{\"refresh_token\": \"SECRET\"}"_s);
        row("header's token", u"X-Auth-Token: SECRET"_s);
        row("csrf", u"x-csrf=SECRET"_s);
        row("private key", u"private_key=SECRET"_s);
        row("key as numbers", u"identity_key:[1, 2, SECRET, 4]"_s);
        row("api hash", u"api_hash=SECRET"_s);
        row("password", u"password=SECRET"_s);
        row("password of two words", u"password=\"two SECRET\""_s);
        row("single quotes", u"passphrase='two SECRET'"_s);
        row("passwd", u"PASSWD: SECRET"_s);
        row("recovery words", u"mnemonic: \"one two SECRET\""_s);
        row("otp", u"otp=SECRET"_s);
        row("in an address", u"GET HTTPS://user:SECRET@example.com/SECRET?access_token=SECRET#SECRET"_s);
        row("websocket", u"dial wss://gateway.example.com/?cid=SECRET"_s);
        row("error with a body", u"bad answer: {\"error\":\"x\",\"session_id\":\"SECRET\"}"_s);
    }
    void secrets()
    {
        QFETCH(QString, line);
        const QString out = m_redactor.text(u"before\n"_s + line + u"\nafter"_s);
        QVERIFY2(!out.contains("SECRET"_L1), qPrintable(out));
        // and only it: the report is of use still
        QVERIFY(out.startsWith("before\n"_L1) && out.endsWith("\nafter"_L1));
    }

    // ---- links

    void openable_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<bool>("good");
        const auto row = [](const char *url, bool good) { QTest::newRow(url) << QString::fromLatin1(url) << good; };
        row("https://example.com/a?b#c", true);
        row("HTTP://example.com", true);
        row("http://192.168.1.1/", true); // (the user's own click)
        row("mailto:a@example.com", true);
        row("tel:+12025550143", true);
        row("tg://resolve?domain=x", true);
        row("file:///etc/passwd", false);
        row("file://server/share/x.exe", false);
        row("FILE:///C:/Windows/System32/calc.exe", false);
        row("smb://server/share", false);
        row("\\\\server\\share\\x.exe", false);
        row("//server/share", false);
        row("/usr/bin/x", false);
        row("C:/Windows/x.exe", false);
        row("javascript:alert(1)", false);
        row("data:text/html,x", false);
        row("ms-msdt:/id PCWDiagnostic", false);
        row("search-ms:query=x", false);
        row("intent://x#Intent;end", false);
        row("content://media/1", false);
        row("vbscript:x", false);
        row("qrc:/x", false);
        row("https://", false);
        row("", false);
    }
    void openable()
    {
        QFETCH(QString, url);
        QFETCH(bool, good);
        QCOMPARE(::openable(QUrl(url)), good);
    }

    // a public page may not send the preview into this computer or its network
    void redirects_data()
    {
        QTest::addColumn<QByteArray>("to");
        for (const char *to : {"http://127.0.0.1/secret", "http://localhost/secret", "http://[::1]/secret", "http://192.168.1.1/", "http://169.254.169.254/latest",
                               "http://router/", "http://2130706433/", "//127.0.0.1/x", "file:///etc/passwd", "ftp://x.invalid/", "http://a:b@x.invalid/"})
            QTest::newRow(to) << QByteArray(to);
    }
    void redirects()
    {
        QFETCH(QByteArray, to);
        const QString url = u"http://page.invalid/%1"_s.arg(qHash(to));
        m_proxy.answers[url] = Proxy::redirect(to);
        QVERIFY(previewOf(url).isEmpty());
        QCOMPARE(m_proxy.asked, QStringList{url});
    }
    void goodRedirect()
    {
        m_proxy.answers[u"http://short.invalid/a"_s] = Proxy::redirect("http://long.invalid/b");
        m_proxy.answers[u"http://long.invalid/b"_s] = Proxy::redirect("/c");
        m_proxy.answers[u"http://long.invalid/c"_s] = Proxy::page("<title>Here</title>");
        QCOMPARE(previewOf(u"http://short.invalid/a"_s).value(u"title"_s).toString(), u"Here"_s);
        QCOMPARE(m_proxy.asked.size(), 3);
    }
    void endlessRedirect()
    {
        m_proxy.answers[u"http://round.invalid/"_s] = Proxy::redirect("http://round.invalid/");
        QVERIFY(previewOf(u"http://round.invalid/"_s).isEmpty());
        QVERIFY(m_proxy.asked.size() <= 6);
    }
    void pictureFromInside()
    {
        m_proxy.answers[u"http://pic.invalid/1"_s] = Proxy::page("<title>T</title><meta property=\"og:image\" content=\"http://127.0.0.1/cam.jpg\">");
        m_proxy.answers[u"http://pic.invalid/2"_s] = Proxy::page("<title>T</title><meta property=\"og:image\" content=\"file:///etc/passwd\">");
        m_proxy.answers[u"http://pic.invalid/3"_s] = Proxy::page("<title>T</title><meta property=\"og:image\" content=\"/i\">");
        m_proxy.answers[u"http://pic.invalid/i"_s] = Proxy::redirect("http://10.0.0.1/cam.jpg");
        for (int i = 1; i <= 3; ++i) {
            const QVariantMap p = previewOf(u"http://pic.invalid/%1"_s.arg(i));
            QCOMPARE(p.value(u"title"_s).toString(), u"T"_s);
            QVERIFY(!p.contains(u"thumbnail_path"_s));
        }
        QCOMPARE(m_proxy.asked.size(), 4);
    }

    // ---- archives

    // a header that promises two gigabytes: none are taken on its word
    void zipBomb()
    {
        QByteArray a = zip::write({{u"a.txt"_s, QByteArray(5000, 'x')}});
        const qsizetype central = a.indexOf("PK\x01\x02");
        QVERIFY(central > 0);
        qToLittleEndian<quint32>(0x7fffff00u, a.data() + central + 24);
        qToLittleEndian<quint32>(0x7fffff00u, a.data() + 22);
        QVERIFY(!zip::read(a, 10, qint64(1) << 40));
        // and one that is as small as it can be is still read
        const QByteArray zeros(4 << 20, '\0');
        const auto back = zip::read(zip::write({{u"z"_s, zeros}}), 1, zeros.size());
        QVERIFY(back && back->at(0).data == zeros);
    }

    void namesInArchives_data()
    {
        QTest::addColumn<QString>("name");
        for (const char *n : {"app/../../out", "../out", "/tmp/km-out", "app/..\\..\\out", "C:/out", "app/C:out", "app/\\\\server\\x", "app/./../../out"})
            QTest::newRow(n) << QString::fromLatin1(n);
    }
    void namesInArchives()
    {
        QFETCH(QString, name);
        QTemporaryDir tmp;
        const QString folder = tmp.filePath(u"here/app"_s);
        QVERIFY(QDir().mkpath(folder));
        QFile f(tmp.filePath(u"u.zip"_s));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(zip::write({{u"app/good"_s, "x"}, {name, "bad"}}));
        f.close();
        QString error;
        QVERIFY(!folderupdate::unpack(f.fileName(), folder, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(QDir(tmp.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), (QStringList{u"here"_s, u"u.zip"_s}));
        QCOMPARE(QDir(tmp.filePath(u"here"_s)).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList{u"app"_s});
        QVERIFY(!QFile::exists(u"/tmp/km-out"_s));
    }

    // ---- updates

    // the file that was checked is the one that is there: one byte changed,
    // another file with the signature of a good one, or the good one renamed
    void swappedUpdate()
    {
        QTemporaryDir tmp;
        const std::string name = "kmessaging-1.0-setup.exe";
        QFile f(tmp.filePath(u"u"_s));
        const auto put = [&f](const QByteArray &data) { return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && (f.close(), true); };
        const auto good = [&](const std::string &as, const std::string &sig) { return kmupdate::verify(as, kmupdate::sha256File(f.fileName().toStdString()), sig); };
        QByteArray data(100000, 'a');
        QVERIFY(put(data));
        const std::string sig = sign(kmupdate::signedText(name, kmupdate::sha256File(f.fileName().toStdString())));
        QVERIFY(good(name, sig));
        QVERIFY(!good("kmessaging-2.0-setup.exe", sig));
        data[99999] = 'b';
        QVERIFY(put(data));
        QVERIFY(!good(name, sig));
        QVERIFY(put(data.left(500)));
        QVERIFY(!good(name, sig));
        QVERIFY(put({}));
        QVERIFY(!good(name, sig));
        QVERIFY(f.remove());
        QVERIFY(!good(name, sig));
        // a signature of zeros (a key of small order would take it), or a long one
        QVERIFY(!kmupdate::verify(name, std::string(64, 'a'), QByteArray(64, '\0').toBase64().toStdString()));
        QVERIFY(!kmupdate::verify(name, std::string(64, 'a'), std::string(100000, 'A')));
    }
};

QTEST_GUILESS_MAIN(TestSecurityRegression)
#include "tst_securityregression.moc"
