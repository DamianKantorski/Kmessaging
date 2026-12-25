// The portable Windows folder brought to a new version by the app in it: the
// (already checked) zip unpacked into a folder inside, then its files put in
// place of the old ones. Windows lets a running program's file be renamed,
// though not written over or deleted: so the old ones are renamed aside
// (*.km-old) and deleted at the next start.
#pragma once

#include <QString>
#include <QStringList>

namespace folderupdate
{
// a file can be made there (Windows' rights can't be read off the folder)
bool writable(const QString &folder);

// the zip's files, without the one folder they are all in, into
// <folder>/.km-update; false, with the reason, when one can't be
bool unpack(const QString &zipFile, const QString &folder, QString *error);

// what unpack() left goes into the folder, `gone` (names in it that the new
// version does not have) out of it. All of it or, with the reason, nothing
bool apply(const QString &folder, const QStringList &gone, QString *error);

// what an update left behind: the old files, an update never put in
void clean(const QString &folder);
}
