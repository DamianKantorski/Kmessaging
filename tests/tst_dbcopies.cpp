#include "dbcopies.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#ifdef Q_OS_UNIX
#include <csignal>
#include <sys/resource.h>
#endif

using namespace Qt::StringLiterals;
using dbcopies::State;

class TestDbCopies : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_tmp;

    // the same folder, seen by an app whose library is of this day
    dbcopies::Database app(int ours) const
    {
        return {m_tmp->path(), {u"db"_s, u"s.db"_s, u"s.db-wal"_s}, u"db/main"_s, u"day"_s, ours, 100};
    }
    void write(const QString &name, const QByteArray &text)
    {
        const QString path = m_tmp->filePath(name);
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(text);
    }
    QByteArray read(const QString &name) const
    {
        QFile f(m_tmp->filePath(name));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : "(none)";
    }
    void database(const QByteArray &text)
    {
        write(u"db/main"_s, text);
        write(u"db/sub/file"_s, text);
        write(u"s.db"_s, text);
    }
    // as a client does it, the library's part being `to`
    void change(int ours, const QByteArray &to)
    {
        const auto db = app(ours);
        QCOMPARE(dbcopies::state(db), State::Older);
        QCOMPARE(dbcopies::save(db), QString());
        QCOMPARE(dbcopies::begin(db, true), QString());
        database(to);
        dbcopies::ended(db);
        QCOMPARE(dbcopies::state(db), State::Same);
    }

private Q_SLOTS:
    void init()
    {
        m_tmp = std::make_unique<QTemporaryDir>();
        QVERIFY(m_tmp->isValid());
    }

    void states()
    {
        QCOMPARE(dbcopies::state(app(100)), State::None);
        database("a");
        // unmarked: from before the days were kept
        QCOMPARE(dbcopies::state(app(100)), State::Same);
        QCOMPARE(dbcopies::state(app(200)), State::Older);
        QCOMPARE(dbcopies::begin(app(200), false), QString());
        QCOMPARE(dbcopies::state(app(200)), State::Same);
        QCOMPARE(dbcopies::state(app(100)), State::Newer);
    }

    void forthAndBack()
    {
        database("old");
        write(u"key"_s, "key"); // not the database's: never touched
        write(u"s.db-wal"_s, "wal");
        change(200, "new");
        QFile::remove(m_tmp->filePath(u"s.db-wal"_s));

        // the older app: refuses, then goes back
        QCOMPARE(dbcopies::state(app(100)), State::Newer);
        QCOMPARE(dbcopies::usableCopy(app(100)), 100);
        QCOMPARE(dbcopies::goBack(app(100)), QString());
        QCOMPARE(dbcopies::state(app(100)), State::Same);
        QCOMPARE(read(u"db/main"_s), "old");
        QCOMPARE(read(u"db/sub/file"_s), "old");
        QCOMPARE(read(u"s.db-wal"_s), "wal");
        QCOMPARE(read(u"key"_s), "key");
        // what it replaced is kept, and no use to it
        QCOMPARE(read(u"before-update/200/db/main"_s), "new");
        QCOMPARE(dbcopies::usableCopy(app(100)), 0);
        QVERIFY(!dbcopies::goBack(app(100)).isEmpty());
        QCOMPARE(read(u"db/main"_s), "old");

        // and the newer app may change it again
        change(200, "newer");
        QCOMPARE(read(u"before-update/100/db/main"_s), "old");
    }

    void undoesAChangeCutShort()
    {
        database("old");
        const auto db = app(200);
        QCOMPARE(dbcopies::save(db), QString());
        QCOMPARE(dbcopies::begin(db, true), QString());
        write(u"db/main"_s, "half");
        write(u"s.db-wal"_s, "half");
        // (the app crashed; whichever version starts next sees it)
        QCOMPARE(dbcopies::state(db), State::CutShort);
        QCOMPARE(dbcopies::state(app(100)), State::CutShort);
        QVERIFY(!dbcopies::failedBefore(db));
        QCOMPARE(dbcopies::undo(db), QString());
        QVERIFY(dbcopies::failedBefore(db));
        QVERIFY(!dbcopies::failedBefore(app(300))); // a later library may do better
        QCOMPARE(read(u"db/main"_s), "old");
        QCOMPARE(read(u"s.db-wal"_s), "(none)");
        QCOMPARE(dbcopies::state(db), State::Older);
        QCOMPARE(dbcopies::state(app(100)), State::Same);
        // the copy is still there for another try
        QCOMPARE(dbcopies::usableCopy(db), 100);
        change(200, "new");
        QVERIFY(!dbcopies::failedBefore(db));
    }

    void undoWithoutACopyLeavesTheDatabase()
    {
        database("old");
        const auto db = app(200);
        QCOMPARE(dbcopies::begin(db, true), QString());
        QCOMPARE(dbcopies::undo(db), QString());
        QCOMPARE(read(u"db/main"_s), "old");
        QCOMPARE(dbcopies::state(db), State::Same);
    }

    void aHalfMadeCopyIsNoCopy()
    {
        database("old");
        write(u"before-update/100/db/main"_s, "half"); // no "made"
        QCOMPARE(dbcopies::usableCopy(app(200)), 0);
        QCOMPARE(dbcopies::save(app(200)), QString()); // in its place
        QCOMPARE(read(u"before-update/100/db/main"_s), "old");
    }

    void copyThatCannotBeMade()
    {
        database("old");
        write(u"before-update"_s, "a file in the way");
        QVERIFY(!dbcopies::save(app(200)).isEmpty());
        QCOMPARE(read(u"db/main"_s), "old");
        QCOMPARE(dbcopies::state(app(200)), State::Older);
    }

    // the disk is full half-way through the copy: the database stays as it is,
    // half a copy is not taken for one, and with room again it is made
    void noSpaceForTheCopy()
    {
#ifndef Q_OS_UNIX
        QSKIP("needs a limit on files");
#else
        const QByteArray big(300000, 'x');
        database(big);
        const auto db = app(200);
        signal(SIGXFSZ, SIG_IGN);
        rlimit was{};
        QCOMPARE(getrlimit(RLIMIT_FSIZE, &was), 0);
        const rlimit small{100000, was.rlim_max};
        QCOMPARE(setrlimit(RLIMIT_FSIZE, &small), 0);
        const QString error = dbcopies::save(db);
        QCOMPARE(setrlimit(RLIMIT_FSIZE, &was), 0);
        QVERIFY(!error.isEmpty());
        QCOMPARE(dbcopies::usableCopy(db), 0);
        QCOMPARE(dbcopies::state(db), State::Older);
        QCOMPARE(read(u"db/main"_s), big);
        QCOMPARE(dbcopies::save(db), QString());
        QCOMPARE(dbcopies::usableCopy(db), 100);
        QCOMPARE(read(u"before-update/100/db/main"_s), big);
#endif
    }

    void pruning()
    {
        database("a");
        change(200, "b");
        change(300, "c");
        change(400, "d");
        dbcopies::prune(app(400));
        QCOMPARE(dbcopies::usableCopy(app(400)), 300);
        QCOMPARE(dbcopies::usableCopy(app(250)), 200);
        QCOMPARE(dbcopies::usableCopy(app(150)), 0);
        write(u"before-update/200/made"_s, "2020-01-01T00:00:00Z\n");
        dbcopies::prune(app(400));
        QCOMPARE(dbcopies::usableCopy(app(250)), 0);
        QVERIFY(dbcopies::copiesSize(app(400)) > 0);
        dbcopies::removeCopies(app(400));
        QCOMPARE(dbcopies::copiesSize(app(400)), 0);
        QCOMPARE(read(u"db/main"_s), "d");
    }
};

QTEST_GUILESS_MAIN(TestDbCopies)
#include "tst_dbcopies.moc"
