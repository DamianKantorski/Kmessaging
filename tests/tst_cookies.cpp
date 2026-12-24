#include "cookies.h"

#include <QTest>

using namespace Qt::StringLiterals;

class TestCookies : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void forms_data()
    {
        QTest::addColumn<QString>("pasted");
        QTest::newRow("pairs") << u"c_user=100; xs=ab=cd%3A"_s;
        QTest::newRow("header") << u"Cookie: c_user=100; xs=ab=cd%3A"_s;
        QTest::newRow("json") << uR"( {"c_user": "100", "xs": "ab=cd%3A"} )"_s;
        QTest::newRow("curl -b") << u"curl 'https://www.messenger.com/' \\\n  -H 'accept: */*' \\\n  -b 'c_user=100; xs=ab=cd%3A'"_s;
        QTest::newRow("curl --cookie") << uR"(curl "https://www.messenger.com/" --cookie "c_user=100; xs=ab=cd%3A")"_s;
        QTest::newRow("curl -H") << u"curl 'https://www.messenger.com/' -H 'cookie: c_user=100; xs=ab=cd%3A' --compressed"_s;
        QTest::newRow("curl $''") << u"curl 'https://www.messenger.com/' -b $'c_user=100; xs=ab=cd%3A'"_s;
    }
    void forms()
    {
        QFETCH(QString, pasted);
        QCOMPARE(cookiesFrom(pasted), (QVariantMap{{u"c_user"_s, u"100"_s}, {u"xs"_s, u"ab=cd%3A"_s}}));
    }

    void nothing()
    {
        QVERIFY(cookiesFrom({}).isEmpty());
        QVERIFY(cookiesFrom(u"hello"_s).isEmpty());
        QVERIFY(cookiesFrom(u"{broken"_s).isEmpty());
        QVERIFY(cookiesFrom(u"=value; ;"_s).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestCookies)
#include "tst_cookies.moc"
