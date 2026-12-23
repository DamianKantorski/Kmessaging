// Small ZIP files (a skin, .kmskin): stored and deflated entries, read whole
// into memory under a limit. zlib does the work; nothing here writes to disk.
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <optional>

namespace zip
{
struct Entry {
    QString name;   // as in the file, with '/' between folders
    QByteArray data;
};

// every file in the archive; nothing when it is damaged, encrypted, or holds
// more than maxFiles files or maxBytes bytes unpacked
std::optional<QList<Entry>> read(const QByteArray &archive, int maxFiles, qint64 maxBytes);
QByteArray write(const QList<Entry> &entries);
}
