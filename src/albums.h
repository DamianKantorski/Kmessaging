// Which of the files sent at once go together: runs of photos and videos, ten
// in one at most (Telegram's limit); any other file, and an empty one, by itself.
#pragma once

#include <QFileInfo>
#include <QList>
#include <QMimeDatabase>
#include <QStringList>

inline QList<QStringList> albumsOf(const QStringList &paths)
{
    constexpr int kMax = 10;
    QList<QStringList> out;
    bool open = false; // the last group takes more
    for (const QString &path : paths) {
        const QString mime = QMimeDatabase().mimeTypeForFile(path).name();
        // (a GIF plays by itself)
        // (an empty file is no picture, and would take the whole album with it)
        const QFileInfo file(path);
        const bool picture = !(file.exists() && file.size() == 0) && ((mime.startsWith(QLatin1String("image/")) && mime != QLatin1String("image/gif")) || mime.startsWith(QLatin1String("video/")));
        if (picture && open && out.last().size() < kMax)
            out.last() << path;
        else
            out << QStringList{path};
        open = picture;
    }
    return out;
}
