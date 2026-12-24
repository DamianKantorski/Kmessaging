#include "skinscheme.h"

#include <QTest>

using namespace Qt::StringLiterals;

class TestSkinScheme : public QObject
{
    Q_OBJECT

    const QJsonObject m_dark{{u"window"_s, u"#131a2b"_s}, {u"view"_s, u"#0d1322"_s}, {u"text"_s, u"#dfe6f5"_s},
                             {u"accent"_s, u"#5b8cff"_s}};

private Q_SLOTS:
    void needsFour()
    {
        QVERIFY(!skinscheme::fromFew(m_dark).isEmpty());
        for (const QString &key : m_dark.keys()) {
            QJsonObject o = m_dark;
            o.remove(key);
            QVERIFY2(skinscheme::fromFew(o).isEmpty(), qPrintable(key));
            o[key] = u"not a colour"_s;
            QVERIFY2(skinscheme::fromFew(o).isEmpty(), qPrintable(key));
        }
    }

    // each colour given is the one the scheme has, and comes back from it
    void eachColourAndBack()
    {
        QJsonObject all;
        int i = 0;
        for (const QString &n : skinscheme::names()) {
            all[n] = QColor(10 + i * 7, 200 - i * 5, 30 + i * 11).name();
            ++i;
        }
        QCOMPARE(skinscheme::few(skinscheme::fromFew(all)), all);
    }

    void workedOutStaysReadable()
    {
        for (const QString &accent : {u"#ffffff"_s, u"#ffee00"_s, u"#000000"_s, u"#2040a0"_s}) {
            QJsonObject o = m_dark;
            o[u"accent"_s] = accent;
            const QJsonObject f = skinscheme::few(skinscheme::fromFew(o));
            QVERIFY2(skinscheme::contrast(QColor(f[u"accentText"_s].toString()), QColor(accent)) >= 4.5, qPrintable(accent));
        }
    }

    // through the file Plasma's own code reads
    void throughAColorsFile()
    {
        const auto s = skinscheme::fromFew(m_dark);
        const auto back = skinscheme::parseColorsFile(skinscheme::writeColorsFile(s, u"Zażółć ]\n[x"_s));
        QCOMPARE(skinscheme::few(back), skinscheme::few(s));
        // and nothing but colours gets in
        const auto bad = skinscheme::parseColorsFile("[Colors:Window]\nBackgroundNormal[$e]=$(rm)\nForegroundNormal=1,2,3\n[Evil]\nA=1\n");
        QCOMPARE(bad.size(), 1);
        QCOMPARE(bad.first().size(), 1);
    }

    void contrast()
    {
        QCOMPARE(qRound(skinscheme::contrast(Qt::white, Qt::black)), 21);
        QCOMPARE(qRound(skinscheme::contrast(Qt::red, Qt::red)), 1);
    }
};

QTEST_GUILESS_MAIN(TestSkinScheme)
#include "tst_skinscheme.moc"
