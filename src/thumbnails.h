// Photos in the transcript, decoded once at the size they are drawn at.
//
// A plain Image decodes its file again every time a bubble scrolls back into
// view (Qt keeps only ~2 MB of unused pictures), and decoding a 12 MP JPEG
// means reading all of it even when only 600 px are shown. Here a scaled copy
// is kept in memory and on disk (cache/thumbs), so the second look costs a
// small JPEG or nothing at all.
//
// QML: Desktop.thumbUrl(path) with a sourceSize, served as image://thumb/...
#pragma once

#include <QQuickAsyncImageProvider>
#include <QThreadPool>

class ThumbnailProvider : public QQuickAsyncImageProvider
{
public:
    ThumbnailProvider();
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;

    // the url QML puts in Image.source for a local file
    static QUrl urlFor(const QString &path);

private:
    QThreadPool m_pool;
};
