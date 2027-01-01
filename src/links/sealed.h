// Files put in one archive locked with a password, as 7-Zip, WinRAR and the
// like open it: .7z (AES-256, the names inside hidden too) or .zip (WinZip's
// AES-256; the names can be seen, and Windows' own Explorer can't open it).
// Or without a password, a plain .zip, to make files smaller. Packed with
// Deflate, which every such program knows; what would not get smaller by it
// (pictures, videos, archives) goes in as it is.
#pragma once

#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

namespace sealed {

enum Kind { Plain = 0, SevenZip = 1, Zip = 2 };
enum Level { Stored = 0, Fast = 1, Normal = 2, Best = 3 };

// whether packing makes any of these smaller, by a taste of each
bool worthPacking(const QStringList &files);

// Blocks: run it on a worker thread. progress gets 0..1. False, with *error
// (or "cancelled") and nothing left at `to`, when it fails.
bool write(Kind kind, const QStringList &files, const QString &to, const QString &password, Level level,
           const std::atomic_bool &cancelled, const std::function<void(double)> &progress, QString *error);

// a password nobody guesses, of letters and digits that are not mixed up
QString newPassword();

// the files' own names, with those that repeat told apart: "a.jpg", "a (2).jpg"
QStringList namesInside(const QStringList &files);

}
