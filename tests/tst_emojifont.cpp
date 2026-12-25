#include "emojifont.h"

#include <QTest>

using namespace Qt::StringLiterals;

class TestEmojiFont : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void families_data()
    {
        QTest::addColumn<QString>("emoji");
        QTest::addColumn<bool>("family");
        QTest::newRow("family") << u"👨‍👩‍👧"_s << true;
        QTest::newRow("family of four") << u"👩‍👩‍👧‍👦"_s << true;
        QTest::newRow("adult and child") << u"🧑‍🧒"_s << true;
        QTest::newRow("heart") << u"👩‍❤️‍👨"_s << true;
        QTest::newRow("kiss") << u"👨‍❤️‍💋‍👨"_s << true;
        QTest::newRow("hands, two tones") << u"🧑🏽‍🤝‍🧑🏻"_s << true;
        QTest::newRow("one person") << u"👩"_s << false;
        QTest::newRow("technologist") << u"👨‍💻"_s << false;
        QTest::newRow("red hair") << u"👩‍🦰"_s << false;
        QTest::newRow("rainbow flag") << u"🏳️‍🌈"_s << false;
        QTest::newRow("a word") << u"abc"_s << false;
    }
    void families()
    {
        QFETCH(QString, emoji);
        QFETCH(bool, family);
        QCOMPARE(emojifont::isFamily(emoji), family);
    }

    void inText()
    {
        const auto f = [](const QString &s) { return emojifont::withSystemFamilies(s, u"Sys"_s); };
        QCOMPARE(f(u"hi 😀 👨‍💻"_s), u"hi 😀 👨‍💻"_s);
        QCOMPARE(f(u"we <b>👨‍👩‍👧</b>!"_s), u"we <b><span style=\"font-family:'Sys'\">👨‍👩‍👧</span></b>!"_s);
        // two in a row, and the text after them
        QCOMPARE(f(u"👨‍👩‍👧👩‍❤️‍👨 x"_s).count(u"<span"_s), 2);
        QVERIFY(f(u"👨‍👩‍👧👩‍❤️‍👨 x"_s).endsWith(u"</span> x"_s));
        // an address is not text
        const QString link = u"<a href=\"https://e.org/👨‍👩‍👧\">x</a>"_s;
        QCOMPARE(f(link), link);
    }
};

QTEST_GUILESS_MAIN(TestEmojiFont)
#include "tst_emojifont.moc"
