// Which of the files sent at once go together: runs of photos and videos, ten
// in one at most (Telegram's limit); any other file by itself.
#pragma once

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
        const bool picture = (mime.startsWith(QLatin1String("image/")) && mime != QLatin1String("image/gif")) || mime.startsWith(QLatin1String("video/"));
        if (picture && open && out.last().size() < kMax)
            out.last() << path;
        else
            out << QStringList{path};
        open = picture;
    }
    return out;
}
