#include "zip.h"

#include <QTest>

using namespace Qt::StringLiterals;

class TestZip : public QObject
{
    Q_OBJECT

    static QByteArray sample()
    {
        return zip::write({{u"skin.json"_s, QByteArray(5000, 'a')}, {u"tło/żółw.txt"_s, "x"}, {u"empty"_s, {}}});
    }

private Q_SLOTS:
    void roundTrip()
    {
        const QByteArray a = sample();
        QVERIFY(a.size() < 5000); // deflated
        const auto r = zip::read(a, 10, 100000);
        QVERIFY(r);
        QCOMPARE(r->size(), 3);
        QCOMPARE(r->at(0).data, QByteArray(5000, 'a'));
        QCOMPARE(r->at(1).name, u"tło/żółw.txt"_s);
        QCOMPARE(r->at(1).data, "x");
        QCOMPARE(r->at(2).data, QByteArray());
    }

    void limits()
    {
        const QByteArray a = sample();
        QVERIFY(!zip::read(a, 2, 100000));
        QVERIFY(!zip::read(a, 10, 5000));
        QVERIFY(zip::read(a, 3, 5001));
    }

    void damaged()
    {
        QVERIFY(!zip::read({}, 10, 100000));
        QVERIFY(!zip::read("not a zip file, though longer than its end record", 10, 100000));
        const QByteArray a = sample();
        // cut anywhere: refused, and nothing read outside it (sanitizers)
        for (qsizetype n = 0; n < a.size(); ++n)
            QVERIFY(!zip::read(a.left(n), 10, 100000));
        // any one byte changed: no crash, whatever the answer
        for (qsizetype n = 0; n < a.size(); ++n) {
            QByteArray b = a;
            b[n] = char(b[n] ^ 0xff);
            (void)zip::read(b, 10, 100000);
        }
    }

    void wrongChecksum()
    {
        QByteArray a = zip::write({{u"f"_s, "hello"}});
        const qsizetype at = a.indexOf("hello");
        QVERIFY(at > 0); // too short to deflate: stored as it is
        a[at] = 'j';
        QVERIFY(!zip::read(a, 10, 100));
    }
};

QTEST_GUILESS_MAIN(TestZip)
#include "tst_zip.moc"
