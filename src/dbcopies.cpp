#include "dbcopies.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStorageInfo>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

constexpr int kKeepDays = 30;
constexpr int kKeepCopies = 2;

// (lupdate files them under the namespace's name)
QString tr(const char *s) { return QCoreApplication::translate("dbcopies", s); }

QString root(const dbcopies::Database &db) { return db.dir + u"/before-update"_s; }
QString copyDir(const dbcopies::Database &db, int day) { return root(db) + u'/' + QString::number(day); }
QString pendingFile(const dbcopies::Database &db) { return root(db) + u"/changing"_s; }
// the day of the library whose change was undone
QString failedFile(const dbcopies::Database &db) { return root(db) + u"/failed"_s; }
// in a copy, written last: when it was made
QString madeFile(const QString &copy) { return copy + u"/made"_s; }

bool writeFile(const QString &path, const QByteArray &text)
{
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(text) == text.size() && f.commit();
}

int readNumber(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(16).trimmed().toInt() : 0;
}

bool removePath(const QString &path)
{
    const QFileInfo i(path);
    if (i.isDir() && !i.isSymLink())
        return QDir(path).removeRecursively();
    return !(i.exists() || i.isSymLink()) || QFile::remove(path);
}

qint64 sizeOf(const QString &path)
{
    if (!QFileInfo(path).isDir())
        return QFileInfo(path).size();
    qint64 n = 0;
    QDirIterator it(path, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext())
        n += it.nextFileInfo().size();
    return n;
}

bool copyPath(const QString &from, const QString &to)
{
    if (!QFileInfo(from).isDir())
        return QFile::copy(from, to) && QFileInfo(to).size() == QFileInfo(from).size();
    if (!QDir().mkpath(to))
        return false;
    const auto list = QDir(from).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    for (const QFileInfo &i : list)
        if (!copyPath(i.filePath(), to + u'/' + i.fileName()))
            return false;
    return true;
}

// the days of the whole copies, newest first
QList<int> copies(const dbcopies::Database &db)
{
    QList<int> days;
    for (const QString &name : QDir(root(db)).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (const int d = name.toInt(); d > 0 && QFile::exists(madeFile(copyDir(db, d))))
            days << d;
    std::sort(days.begin(), days.end(), std::greater<>());
    return days;
}

// the database's files from one folder to another; all of them, or none
bool moveFiles(const QStringList &files, const QString &from, const QString &to)
{
    QStringList moved;
    for (const QString &f : files) {
        if (!QFileInfo::exists(from + u'/' + f))
            continue;
        if (!QDir().rename(from + u'/' + f, to + u'/' + f)) {
            for (const QString &m : std::as_const(moved))
                QDir().rename(to + u'/' + m, from + u'/' + m);
            return false;
        }
        moved << f;
    }
    return true;
}

} // namespace

namespace dbcopies {

int day(const Database &db)
{
    const int d = readNumber(db.dir + u'/' + db.dayFile);
    return d > 0 ? d : db.unmarked;
}

State state(const Database &db)
{
    if (QFile::exists(pendingFile(db)))
        return State::CutShort;
    if (!QFileInfo::exists(db.dir + u'/' + db.main))
        return State::None;
    const int d = day(db);
    return d == db.ours ? State::Same : d > db.ours ? State::Newer : State::Older;
}

QString save(const Database &db)
{
    const int d = day(db);
    const QString part = root(db) + u"/part"_s;
    if (!removePath(part) || !QDir().mkpath(part))
        return tr("The copy of the database could not be made.");
    qint64 size = 0;
    for (const QString &f : db.files)
        size += sizeOf(db.dir + u'/' + f);
    // and as much again, as the library may write the database anew
    const qint64 room = QStorageInfo(part).bytesAvailable();
    if (room >= 0 && room < 2 * size) {
        removePath(part);
        return tr("There is not enough room on the disk for a copy of the database.");
    }
    bool ok = true;
    for (const QString &f : db.files)
        if (ok && QFileInfo::exists(db.dir + u'/' + f))
            ok = copyPath(db.dir + u'/' + f, part + u'/' + f);
    ok = ok && writeFile(madeFile(part), QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toUtf8() + '\n')
        && removePath(copyDir(db, d)) && QDir().rename(part, copyDir(db, d));
    if (!ok) {
        removePath(part);
        return tr("The copy of the database could not be made.");
    }
    return {};
}

QString begin(const Database &db, bool changing)
{
    const bool ok = QDir().mkpath(db.dir)
        // which copy undoes it (0: none was made)
        && (!changing || QFile::exists(pendingFile(db))
            || (QDir().mkpath(root(db))
                && writeFile(pendingFile(db),
                             QByteArray::number(copies(db).contains(day(db)) ? day(db) : 0) + '\n')))
        && writeFile(db.dir + u'/' + db.dayFile, QByteArray::number(db.ours) + '\n');
    return ok ? QString() : tr("The database's folder can't be written to.");
}

void ended(const Database &db)
{
    QFile::remove(pendingFile(db));
    QFile::remove(failedFile(db));
}

bool failedBefore(const Database &db)
{
    return readNumber(failedFile(db)) == db.ours;
}

QString undo(const Database &db)
{
    const int d = readNumber(pendingFile(db));
    // (the library that began it: its day is beside the database)
    writeFile(failedFile(db), QByteArray::number(day(db)) + '\n');
    if (d <= 0) {
        // no copy: what is there stays, and is tried again as it is
        QFile::remove(pendingFile(db));
        return {};
    }
    const QString copy = copyDir(db, d);
    if (!QFile::exists(madeFile(copy)))
        return tr("The copy of the database is gone.");
    // copied beside first, so that being cut short here too loses nothing:
    // the note that says so goes last
    const QString part = root(db) + u"/part"_s;
    bool ok = removePath(part) && QDir().mkpath(part);
    for (const QString &f : db.files)
        if (ok && QFileInfo::exists(copy + u'/' + f))
            ok = copyPath(copy + u'/' + f, part + u'/' + f);
    if (!ok) {
        removePath(part);
        return tr("The database could not be brought back from its copy.");
    }
    for (const QString &f : db.files)
        ok = removePath(db.dir + u'/' + f) && ok;
    ok = ok && moveFiles(db.files, part, db.dir)
        && writeFile(db.dir + u'/' + db.dayFile, QByteArray::number(d) + '\n') && QFile::remove(pendingFile(db));
    removePath(part);
    return ok ? QString() : tr("The database could not be brought back from its copy.");
}

int usableCopy(const Database &db)
{
    const QList<int> all = copies(db);
    for (int d : all)
        if (d <= db.ours)
            return d;
    return 0;
}

QString goBack(const Database &db)
{
    const QString failed = tr("The database could not be brought back from its copy.");
    const int to = usableCopy(db), from = day(db);
    if (to <= 0 || from <= db.ours)
        return failed;
    const QString copy = copyDir(db, to), aside = copyDir(db, from);
    if (!removePath(aside) || !QDir().mkpath(aside) || !moveFiles(db.files, db.dir, aside))
        return failed;
    if (!moveFiles(db.files, copy, db.dir)) {
        moveFiles(db.files, aside, db.dir);
        return failed;
    }
    if (!writeFile(db.dir + u'/' + db.dayFile, QByteArray::number(to) + '\n')) {
        moveFiles(db.files, db.dir, copy);
        moveFiles(db.files, aside, db.dir);
        return failed;
    }
    writeFile(madeFile(aside), QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toUtf8() + '\n');
    removePath(copy);
    return {};
}

void prune(const Database &db)
{
    if (QFile::exists(pendingFile(db)))
        return;
    int kept = 0;
    const QList<int> all = copies(db);
    for (int d : all) {
        QFile f(madeFile(copyDir(db, d)));
        const QDateTime made = f.open(QIODevice::ReadOnly)
            ? QDateTime::fromString(QString::fromLatin1(f.readAll()).trimmed(), Qt::ISODate)
            : QDateTime();
        f.close();
        if (kept >= kKeepCopies || (made.isValid() && made.daysTo(QDateTime::currentDateTimeUtc()) > kKeepDays))
            removePath(copyDir(db, d));
        else
            ++kept;
    }
}

void removeCopies(const Database &db)
{
    // (a change under way keeps the copy that would undo it)
    if (!QFile::exists(pendingFile(db)))
        removePath(root(db));
}

qint64 copiesSize(const Database &db)
{
    return QFileInfo::exists(root(db)) ? sizeOf(root(db)) : 0;
}

} // namespace dbcopies
