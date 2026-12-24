#include "privatefiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

class TestPrivateFiles : public QObject
{
    Q_OBJECT

    static constexpr auto others = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
        | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;

private Q_SLOTS:
    void closesAnOpenFolder()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.filePath(u"data"_s);
        QVERIFY(QDir().mkpath(dir));
        QVERIFY(QFile::setPermissions(dir, QFileInfo(tmp.path()).permissions() | others));
        QFile f(dir + u"/db.sqlite"_s);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("kept");
        f.close();

        QVERIFY(privatefiles::protect({dir}));
        QCOMPARE(QFileInfo(dir).permissions() & others, QFileDevice::Permissions());
        // still the user's own, with what was in it
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), "kept");
    }

    void makesAMissingFolder()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.filePath(u"a/b"_s);
        QVERIFY(privatefiles::protect({dir}));
        QVERIFY(QFileInfo(dir).isDir());
        QCOMPARE(QFileInfo(dir).permissions() & others, QFileDevice::Permissions());
    }

    void reportsAFailureAndGoesOn()
    {
        QTemporaryDir tmp;
        QFile f(tmp.filePath(u"file"_s));
        QVERIFY(f.open(QIODevice::WriteOnly));
        const QString good = tmp.filePath(u"good"_s);
        QVERIFY(!privatefiles::protect({tmp.filePath(u"file/under"_s), good}));
        QCOMPARE(QFileInfo(good).permissions() & others, QFileDevice::Permissions());
    }

    void coversDataCacheAndSettings()
    {
        const QStringList all = privatefiles::folders();
        QCOMPARE(all.size(), 3);
        for (const QString &dir : all)
            QVERIFY2(QDir::isAbsolutePath(dir), qPrintable(dir));
        QVERIFY(all.last().endsWith(u"/kmessaging"_s));
    }
};

QTEST_GUILESS_MAIN(TestPrivateFiles)
#include "tst_privatefiles.moc"
