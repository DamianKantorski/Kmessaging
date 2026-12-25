#include "folderupdate.h"
#include "zip.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

class TestFolderUpdate : public QObject
{
    Q_OBJECT

    static void put(const QString &file, const QByteArray &data)
    {
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
    static QByteArray get(const QString &file)
    {
        QFile f(file);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(none)");
    }
    static QStringList list(const QString &dir)
    {
        return QDir(dir).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
    }

private Q_SLOTS:
    void replaces()
    {
        QTemporaryDir d, z;
        const QString app = d.path(), file = z.filePath(u"u.zip"_s);
        put(app + u"/app.exe"_s, "old");
        put(app + u"/own.txt"_s, "the user's");
        put(file, zip::write({{u"App/app.exe"_s, "new"}, {u"App/sub/more.dll"_s, "more"}}));
        QString error;
        QVERIFY2(folderupdate::unpack(file, app, &error), qPrintable(error));
        QCOMPARE(get(app + u"/app.exe"_s), "old");
        QVERIFY2(folderupdate::apply(app, {}, &error), qPrintable(error));
        QCOMPARE(get(app + u"/app.exe"_s), "new");
        QCOMPARE(get(app + u"/sub/more.dll"_s), "more");
        QCOMPARE(get(app + u"/app.exe.km-old"_s), "old");
        folderupdate::clean(app);
        QCOMPARE(list(app), QStringList({u"app.exe"_s, u"own.txt"_s, u"sub"_s}));
        QCOMPARE(get(app + u"/own.txt"_s), "the user's");
    }

    // over to the other flavour: the programs of this one go
    void removesGone()
    {
        QTemporaryDir d, z;
        const QString app = d.path(), file = z.filePath(u"u.zip"_s);
        put(app + u"/a.exe"_s, "a");
        put(app + u"/both.dll"_s, "1");
        put(file, zip::write({{u"B/b.exe"_s, "b"}, {u"B/both.dll"_s, "2"}}));
        QString error;
        QVERIFY(folderupdate::unpack(file, app, &error));
        QVERIFY(folderupdate::apply(app, {u"a.exe"_s, u"both.dll"_s, u"never.exe"_s}, &error));
        folderupdate::clean(app);
        QCOMPARE(list(app), QStringList({u"b.exe"_s, u"both.dll"_s}));
        QCOMPARE(get(app + u"/both.dll"_s), "2");
    }

    // one that can't be put in: everything as it was
    void undone()
    {
        QTemporaryDir d, z;
        const QString app = d.path(), file = z.filePath(u"u.zip"_s);
        put(app + u"/a.exe"_s, "old");
        put(app + u"/sub"_s, "a file where a folder should go");
        put(file, zip::write({{u"A/a.exe"_s, "new"}, {u"A/sub/x"_s, "x"}}));
        QString error;
        QVERIFY(folderupdate::unpack(file, app, &error));
        QVERIFY(!folderupdate::apply(app, {}, &error));
        QVERIFY(!error.isEmpty());
        folderupdate::clean(app);
        QCOMPARE(list(app), QStringList({u"a.exe"_s, u"sub"_s}));
        QCOMPARE(get(app + u"/a.exe"_s), "old");
    }

    void refused_data()
    {
        QTest::addColumn<QByteArray>("archive");
        QTest::newRow("up") << zip::write({{u"A/../../x"_s, "x"}});
        QTest::newRow("up, Windows") << zip::write({{u"A/..\\..\\x"_s, "x"}});
        QTest::newRow("drive") << zip::write({{u"A/C:x"_s, "x"}});
        QTest::newRow("absolute") << zip::write({{u"/x"_s, "x"}, {u"A/x"_s, "x"}});
        QTest::newRow("two folders") << zip::write({{u"A/x"_s, "x"}, {u"B/x"_s, "x"}});
        QTest::newRow("no folder") << zip::write({{u"x"_s, "x"}});
        QTest::newRow("empty") << zip::write({});
        QTest::newRow("cut") << zip::write({{u"A/x"_s, "x"}}).chopped(5);
    }
    void refused()
    {
        QFETCH(QByteArray, archive);
        QTemporaryDir d, z;
        const QString file = z.filePath(u"u.zip"_s);
        put(file, archive);
        QString error;
        QVERIFY(!folderupdate::unpack(file, d.path(), &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(list(d.path()), QStringList());
    }

    void writable()
    {
        QTemporaryDir d;
        QVERIFY(folderupdate::writable(d.path()));
        QVERIFY(!folderupdate::writable(d.path() + u"/none"_s));
        QCOMPARE(list(d.path()), QStringList());
    }
};

QTEST_GUILESS_MAIN(TestFolderUpdate)
#include "tst_folderupdate.moc"
