// Several chats as one: the order, no gaps while older ones load, and the
// groups' file
#include "linked/groups.h"
#include "linked/merge.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

using namespace Qt::StringLiterals;
using linked::Merge;

class TestLinked : public QObject
{
    Q_OBJECT

    static QStringList order(const Merge &m)
    {
        const auto v = m.visible();
        QStringList ids = v.keys();
        std::sort(ids.begin(), ids.end(), [&](const QString &a, const QString &b) { return v[a] < v[b]; });
        return ids;
    }

private Q_SLOTS:
    void byTimeSent()
    {
        Merge m(2);
        m.put(0, u"a1"_s, 100, "1");
        m.put(1, u"b1"_s, 150, "9");
        m.put(0, u"a2"_s, 200, "2");
        m.put(1, u"b0"_s, 50, "8");
        // (a time with the top byte set, and one moment in one source)
        m.put(0, u"a4"_s, 1798452000000, "4");
        m.put(0, u"a3"_s, 1798452000000, "3");
        m.setState(0, true, false);
        m.setState(1, true, false);
        QCOMPARE(order(m), (QStringList{u"b0"_s, u"a1"_s, u"b1"_s, u"a2"_s, u"a3"_s, u"a4"_s}));
        QVERIFY(m.exhausted());
        QCOMPARE(m.behind(), -1);
    }

    void noGaps()
    {
        // one busy chat, loaded back to 900; a quiet one, back to 100
        Merge m(2);
        m.put(0, u"busy9"_s, 900, "9");
        m.put(0, u"busy10"_s, 1000, "10");
        m.put(1, u"quiet1"_s, 100, "1");
        m.put(1, u"quiet2"_s, 950, "2");
        m.setState(0, true, true);
        m.setState(1, true, true);
        // what is before 900 waits: the busy chat has some there
        QCOMPARE(order(m), (QStringList{u"busy9"_s, u"quiet2"_s, u"busy10"_s}));
        QCOMPARE(m.behind(), 0);
        m.put(0, u"busy1"_s, 90, "1");
        QCOMPARE(order(m), (QStringList{u"quiet1"_s, u"busy9"_s, u"quiet2"_s, u"busy10"_s}));
        QCOMPARE(m.behind(), 1);
        m.setState(1, true, false);
        QCOMPARE(m.behind(), 0);
        QVERIFY(!m.exhausted());
        m.setState(0, true, false);
        QCOMPARE(order(m).first(), u"busy1"_s);
    }

    void waitsForAllAndSkipsTheUnreachable()
    {
        Merge m(2);
        m.put(0, u"a"_s, 10, "a");
        m.setState(0, true, false);
        QVERIFY(!m.ready());
        QVERIFY(m.visible().isEmpty()); // the other may have newer ones
        m.setState(1, false, false);    // its network is logged out
        QVERIFY(m.ready());
        QCOMPARE(order(m), QStringList{u"a"_s});
    }

    void newestSeen()
    {
        Merge m(1);
        m.put(0, u"a"_s, 10, "a");
        m.put(0, u"b"_s, 20, "b");
        m.put(0, u"c"_s, 20, "c");
        QCOMPARE(m.newest(0, 15), u"a"_s);
        QCOMPARE(m.newest(0, 99), u"c"_s);
        QVERIFY(m.newest(0, 5).isEmpty());
        m.remove(0, u"c"_s);
        QCOMPARE(m.newest(0, 99), u"b"_s);
    }

    void file()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"x/linked.json"_s);
        QVERIFY(linked::load(path).isEmpty());
        const QList<linked::Group> groups{{linked::newId(), u"Jan „J” Kowalski 🧀"_s,
                                           {{u"wa:!a:b"_s, u"Jan"_s}, {u"tg:12"_s, u"Janek"_s}}, u"tg:12"_s, true}};
        QVERIFY(linked::save(path, groups));
        QCOMPARE(linked::load(path), groups);
        QFile f(path);
        QCOMPARE(f.permissions() & (QFileDevice::ReadOther | QFileDevice::ReadGroup), QFileDevice::Permissions());
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write("{\"gro") > 0);
        f.close();
        QVERIFY(linked::load(path).isEmpty());
        QVERIFY(QFile::exists(path + u".broken"_s));
    }
};

QTEST_GUILESS_MAIN(TestLinked)
#include "tst_linked.moc"
