#include "linkpreviews.h"

#include <QTest>
#include <QUrl>

using namespace Qt::StringLiterals;

class TestLinkPreviews : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void firstUrl()
    {
        QCOMPARE(LinkPreviews::firstUrl(u"see https://a.pl/x, then https://b.pl"_s), u"https://a.pl/x"_s);
        QCOMPARE(LinkPreviews::firstUrl(u"(https://a.pl/x)."_s), u"https://a.pl/x"_s);
        QCOMPARE(LinkPreviews::firstUrl(u"https://pl.wikipedia.org/wiki/Zamek_(budowla)"_s),
                 u"https://pl.wikipedia.org/wiki/Zamek_(budowla)"_s);
        QCOMPARE(LinkPreviews::firstUrl(u"no link, ftp://a.pl"_s), QString());
    }

    void knownSite()
    {
        QVERIFY(LinkPreviews::knownSite(u"www.YouTube.com"_s));
        QVERIFY(!LinkPreviews::knownSite(u"notyoutube.com"_s));
        QVERIFY(!LinkPreviews::knownSite(u"youtube.com.evil.pl"_s));
        QVERIFY(LinkPreviews::knownSite(u"blog.example.pl"_s, {u"example.pl"_s}));
    }

    // a message must not make the app call into the local network
    void safeUrl_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<bool>("safe");
        const auto row = [](const char *url, bool safe) { QTest::newRow(url) << QString::fromLatin1(url) << safe; };
        row("https://example.com/a", true);
        row("http://93.184.215.14/", true);
        row("https://[2606:4700::1111]/", true);
        row("ftp://example.com/", false);
        row("file:///etc/passwd", false);
        row("https://user:pw@example.com/", false);
        row("http://localhost:8080/", false);
        row("http://LOCALHOST/", false);
        row("http://router.lan/", false);
        row("http://127.0.0.1/", false);
        row("http://127.1/", false);
        row("http://2130706433/", false);
        row("http://0x7f000001/", false);
        row("http://10.1.2.3/", false);
        row("http://172.31.0.1/", false);
        row("http://192.168.1.1/", false);
        row("http://169.254.169.254/latest/meta-data", false);
        row("http://[::1]/", false);
        row("http://[::ffff:127.0.0.1]/", false);
        row("http://[fd00::1]/", false);
        row("http://[fe80::1]/", false);
        row("http://localhost./", false);
        row("http://router.lan./", false);
        row("http://router/", false);
        row("http://example.com./", true);
    }
    void safeUrl()
    {
        QFETCH(QString, url);
        QFETCH(bool, safe);
        QCOMPARE(LinkPreviews::safeUrl(QUrl(url)), safe);
    }

    void parseHtml()
    {
        const QVariantMap p = LinkPreviews::parseHtml(
            "<html><head><title>Plain</title>"
            "<meta property=\"og:title\" content=\"Kot &amp; pies\">"
            "<meta content='Opis' name='description'>"
            "<META property='og:image' content='/img/a.jpg'></head>"
            "<body><meta property=\"og:site_name\" content=\"from the body\"></body></html>",
            QUrl(u"https://example.com/post/1"_s));
        QCOMPARE(p.value(u"title"_s).toString(), u"Kot & pies"_s);
        QCOMPARE(p.value(u"description"_s).toString(), u"Opis"_s);
        QCOMPARE(p.value(u"image"_s).toString(), u"https://example.com/img/a.jpg"_s);
        QCOMPARE(p.value(u"site_name"_s).toString(), QString());

        const QVariantMap t = LinkPreviews::parseHtml("<title> Only\n a title </title>", QUrl(u"https://a.pl"_s));
        QCOMPARE(t.value(u"title"_s).toString(), u"Only a title"_s);
    }
};

QTEST_MAIN(TestLinkPreviews)
#include "tst_linkpreviews.moc"
