#include "albums.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

class TestAlbums : public QObject
{
    Q_OBJECT

    static QStringList photos(int n)
    {
        QStringList l;
        for (int i = 0; i < n; ++i)
            l << u"/x/%1.jpg"_s.arg(i);
        return l;
    }

private Q_SLOTS:
    void tens()
    {
        const QList<QStringList> g = albumsOf(photos(23));
        QCOMPARE(g.size(), 3);
        QCOMPARE(g[0].size(), 10);
        QCOMPARE(g[1].size(), 10);
        QCOMPARE(g[2].size(), 3);
        QCOMPARE(g[2].last(), u"/x/22.jpg"_s);
        QVERIFY(albumsOf({}).isEmpty());
    }
    void othersApart()
    {
        // in the order they were picked
        const QList<QStringList> g = albumsOf({u"/a.png"_s, u"/b.mp4"_s, u"/c.pdf"_s, u"/d.gif"_s, u"/e.jpg"_s, u"/f.webp"_s});
        QCOMPARE(g, (QList<QStringList>{{u"/a.png"_s, u"/b.mp4"_s}, {u"/c.pdf"_s}, {u"/d.gif"_s}, {u"/e.jpg"_s, u"/f.webp"_s}}));
    }
    // an empty one is no picture, whatever it is called
    void emptyOnes()
    {
        QTemporaryDir dir;
        const auto put = [&](const QString &name, const QByteArray &data) {
            QFile f(dir.filePath(name));
            return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() ? f.fileName() : QString();
        };
        const QByteArray png("\x89PNG\r\n\x1a\n\0\0\0\rIHDR", 16);
        const QString a = put(u"a.png"_s, png), empty = put(u"empty.jpg"_s, {}), b = put(u"b.png"_s, png),
                      c = put(u"no ending"_s, png);
        QCOMPARE(albumsOf({a, empty, b, c}), (QList<QStringList>{{a}, {empty}, {b, c}}));
        // the same one twice, and one that is gone by now: each in its place
        QCOMPARE(albumsOf({a, a, u"/gone/x.png"_s}), (QList<QStringList>{{a, a, u"/gone/x.png"_s}}));
    }
};

QTEST_GUILESS_MAIN(TestAlbums)
#include "tst_albums.moc"
