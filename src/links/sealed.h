// Files put in one archive locked with a password, as 7-Zip, WinRAR and the
// like open it: .7z (AES-256, the names inside hidden too) or .zip (WinZip's
// AES-256; the names can be seen, and Windows' own Explorer can't open it).
// Nothing is compressed: what gets sent is mostly pictures, videos and
// archives, which would not get smaller.
#pragma once

#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

namespace sealed {

enum Kind { SevenZip = 1, Zip = 2 };

// Blocks: run it on a worker thread. progress gets 0..1. False, with *error
// (or "cancelled") and nothing left at `to`, when it fails.
bool write(Kind kind, const QStringList &files, const QString &to, const QString &password,
           const std::atomic_bool &cancelled, const std::function<void(double)> &progress, QString *error);

// a password nobody guesses, of letters and digits that are not mixed up
QString newPassword();

// the files' own names, with those that repeat told apart: "a.jpg", "a (2).jpg"
QStringList namesInside(const QStringList &files);

}
