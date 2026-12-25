#include "folderupdate.h"

#include "zip.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QThread>

using namespace Qt::StringLiterals;

namespace
{
constexpr int kMaxFiles = 1000;
constexpr qint64 kMaxBytes = qint64(1) << 30;
const QString kOld = u".km-old"_s;

QString stage(const QString &folder) { return folder + u"/.km-update"_s; }

// a name that stays inside the folder, on Windows too
bool harmless(const QString &name)
{
    if (name.isEmpty() || name.contains(u'\\') || name.contains(u':'))
        return false;
    const QStringList parts = name.split(u'/');
    for (const QString &p : parts) {
        if (p.isEmpty() || p == "."_L1 || p == ".."_L1)
            return false;
    }
    return true;
}

// a virus scanner may hold a new file for a moment
bool rename(const QString &from, const QString &to)
{
    for (int i = 0; i < 15; ++i) {
        if (i > 0)
            QThread::msleep(200);
        if (QDir().rename(from, to)) // (not QFile's: that would copy)
            return true;
        if (!QFile::exists(from))
            return false;
    }
    return false;
}

// a free name for the old file (an earlier one may still be in use)
QString asideName(const QString &file)
{
    QString name = file + kOld;
    for (int i = 2; QFile::exists(name) && !QFile::remove(name); ++i)
        name = file + kOld + QString::number(i);
    return name;
}

void removeOld(const QString &folder)
{
    QStringList old;
    for (QDirIterator it(folder, {u"*"_s + kOld + u"*"_s}, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories); it.hasNext();)
        old.append(it.next());
    for (const QString &f : std::as_const(old))
        QFile::remove(f);
}
}

bool folderupdate::writable(const QString &folder)
{
    QTemporaryFile probe(folder + u"/.km-XXXXXX"_s);
    return probe.open();
}

bool folderupdate::unpack(const QString &zipFile, const QString &folder, QString *error)
{
    const QString to = stage(folder);
    QDir(to).removeRecursively();
    QFile in(zipFile);
    const uchar *map = in.open(QIODevice::ReadOnly) ? in.map(0, in.size()) : nullptr;
    if (!map) {
        *error = in.errorString();
        return false;
    }
    QString why = QCoreApplication::translate("Updater", "the file is damaged");
    QString top;
    int files = 0;
    const bool ok = zip::each(QByteArray::fromRawData(reinterpret_cast<const char *>(map), in.size()), kMaxFiles, kMaxBytes,
                              [&](const zip::Entry &e) {
        const QString first = e.name.section(u'/', 0, 0) + u'/', name = e.name.section(u'/', 1);
        if (top.isEmpty())
            top = first;
        if (first != top || !harmless(name))
            return false;
        const QString path = to + u'/' + name;
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly) || out.write(e.data) != e.data.size() || !out.flush()) {
            why = out.errorString();
            return false;
        }
        ++files;
        return true;
    });
    if (ok && files > 0)
        return true;
    QDir(to).removeRecursively();
    *error = why;
    return false;
}

bool folderupdate::apply(const QString &folder, const QStringList &gone, QString *error)
{
    const QString from = stage(folder);
    QStringList names;
    for (QDirIterator it(from, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories); it.hasNext();)
        names.append(QDir(from).relativeFilePath(it.next()));
    if (names.isEmpty()) {
        *error = QCoreApplication::translate("Updater", "the file is damaged");
        return false;
    }
    // done so far, to be undone
    QList<std::pair<QString, QString>> moved;
    const auto move = [&](const QString &a, const QString &b) {
        if (!rename(a, b)) {
            *error = QDir::toNativeSeparators(a);
            return false;
        }
        moved.append({a, b});
        return true;
    };
    const auto all = [&] {
        for (const QString &n : std::as_const(names)) {
            const QString path = folder + u'/' + n;
            QDir().mkpath(QFileInfo(path).absolutePath());
            if (QFile::exists(path) && !move(path, asideName(path)))
                return false;
            if (!move(from + u'/' + n, path))
                return false;
        }
        for (const QString &n : gone) {
            const QString path = folder + u'/' + n;
            if (!names.contains(n) && QFile::exists(path) && !move(path, asideName(path)))
                return false;
        }
        return true;
    };
    if (!all()) {
        for (auto it = moved.crbegin(); it != moved.crend(); ++it)
            rename(it->second, it->first);
        return false;
    }
    QDir(from).removeRecursively();
    return true;
}

void folderupdate::clean(const QString &folder)
{
    QDir(stage(folder)).removeRecursively();
    removeOld(folder);
}
