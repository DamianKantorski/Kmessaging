#include "thumbnails.h"

#include <QCache>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QImageReader>
#include <QMutex>
#include <QRunnable>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <cmath>
#include <memory>

namespace {
// decoded thumbnails in memory, cost in KiB. Small: what is on screen is in
// Qt's own image cache and on the GPU anyway, and the disk cache is quick
constexpr int kMemoryKiB = 12 * 1024;
// a file on disk older than this goes at the next start (made again if needed)
constexpr int kKeepDays = 60;

QMutex g_lock;
QCache<QString, QImage> g_memory(kMemoryKiB);

QString thumbDir()
{
    static const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/thumbs");
    return dir;
}

QImage fromMemory(const QString &key)
{
    QMutexLocker l(&g_lock);
    const QImage *img = g_memory.object(key);
    return img ? *img : QImage();
}

void toMemory(const QString &key, const QImage &img)
{
    QMutexLocker l(&g_lock);
    g_memory.insert(key, new QImage(img), std::max<qsizetype>(1, img.sizeInBytes() / 1024));
}

// the size the picture is decoded at: filling the requested box (the bubble
// crops it), never larger than the picture
QSize targetSize(const QSize &shown, const QSize &requested)
{
    if (!shown.isValid())
        return {};
    if (requested.width() <= 0 && requested.height() <= 0)
        return shown;
    double k = 0;
    if (requested.width() > 0)
        k = std::max(k, double(requested.width()) / shown.width());
    if (requested.height() > 0)
        k = std::max(k, double(requested.height()) / shown.height());
    if (k <= 0 || k >= 1)
        return shown;
    return QSize(std::max(1, int(std::ceil(shown.width() * k))), std::max(1, int(std::ceil(shown.height() * k))));
}

// What is asked for, and the way back to whoever asked. Qt's picture thread
// deletes its answer as soon as it hears that it is finished: said from the
// thread that decodes, by an answer that was the work too, that could be
// before the saying was over, and the app ended (until 0.11.0). So the work is
// an object of its own, and the answer says it in its own thread.
class Response : public QQuickImageResponse
{
public:
    struct Asked
    {
        QMutex lock;
        Response *who = nullptr;
    };

    Response()
        : m_asked(std::make_shared<Asked>())
    {
        m_asked->who = this;
    }
    ~Response() override
    {
        QMutexLocker l(&m_asked->lock);
        m_asked->who = nullptr;
    }

    std::shared_ptr<Asked> asked() const { return m_asked; }

    QQuickTextureFactory *textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }
    QString errorString() const override { return m_error; }

    // from the thread that decodes; nobody may be there any more
    static void tell(const std::shared_ptr<Asked> &asked, const QImage &image, const QString &error)
    {
        QMutexLocker l(&asked->lock);
        if (Response *r = asked->who)
            QMetaObject::invokeMethod(r, [r, image, error] {
                r->m_image = image;
                r->m_error = error;
                Q_EMIT r->finished();
            }, Qt::QueuedConnection);
    }

private:
    std::shared_ptr<Asked> m_asked;
    QImage m_image;
    QString m_error;
};

class Work : public QRunnable
{
public:
    Work(const QString &path, const QSize &requested, std::shared_ptr<Response::Asked> asked)
        : m_path(path)
        , m_requested(requested)
        , m_asked(std::move(asked))
    {
    }

    void run() override
    {
        {
            // (scrolled past before its turn came)
            QMutexLocker l(&m_asked->lock);
            if (!m_asked->who)
                return;
        }
        load();
        Response::tell(m_asked, m_image, m_error);
    }

private:
    void load()
    {
        const QFileInfo fi(m_path);
        if (!fi.isFile()) {
            m_error = QStringLiteral("no such file: %1").arg(m_path);
            return;
        }
        const QString key = QStringLiteral("%1|%2|%3|%4x%5")
                                .arg(m_path)
                                .arg(fi.size())
                                .arg(fi.lastModified().toMSecsSinceEpoch())
                                .arg(m_requested.width())
                                .arg(m_requested.height());
        m_image = fromMemory(key);
        if (!m_image.isNull())
            return;

        const QString hash = QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex());
        const QString cached = thumbDir() + QLatin1Char('/') + hash;
        for (const char *ext : {".jpg", ".png"}) {
            const QString f = cached + QLatin1String(ext);
            if (QFileInfo::exists(f) && m_image.load(f)) {
                toMemory(key, m_image);
                return;
            }
        }

        QImageReader reader(m_path);
        reader.setAutoTransform(true);
        QSize raw = reader.size();
        // the size as shown: a phone photo turned on its side has its
        // width and height swapped by the EXIF orientation
        const bool turned = reader.transformation() & QImageIOHandler::TransformationRotate90;
        const QSize shown = turned ? raw.transposed() : raw;
        const QSize target = targetSize(shown, m_requested);
        const bool scaled = target.isValid() && target != shown;
        if (scaled)
            reader.setScaledSize(turned ? target.transposed() : target);
        m_image = reader.read();
        if (m_image.isNull()) {
            m_error = reader.errorString();
            return;
        }
        toMemory(key, m_image);

        // worth keeping only when it is much smaller than its source
        if (scaled && qint64(target.width()) * target.height() * 2 < qint64(shown.width()) * shown.height()) {
            QDir().mkpath(thumbDir());
            const bool alpha = m_image.hasAlphaChannel();
            QSaveFile out(cached + QLatin1String(alpha ? ".png" : ".jpg"));
            if (out.open(QIODevice::WriteOnly) && m_image.save(&out, alpha ? "PNG" : "JPG", alpha ? -1 : 90))
                out.commit();
        }
    }

    QString m_path;
    QSize m_requested;
    std::shared_ptr<Response::Asked> m_asked;
    QImage m_image;
    QString m_error;
};
} // namespace

ThumbnailProvider::ThumbnailProvider()
{
    // two decodes at once: a screenful arrives quicker, the GUI keeps a core
    m_pool.setMaxThreadCount(2);
    // forget thumbnails nobody looked at for a while
    m_pool.start([] {
        const QDateTime old = QDateTime::currentDateTime().addDays(-kKeepDays);
        QDirIterator it(thumbDir(), QDir::Files);
        while (it.hasNext()) {
            const QFileInfo fi(it.next());
            if (fi.lastModified() < old)
                QFile::remove(fi.filePath());
        }
    });
}

QQuickImageResponse *ThumbnailProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    auto *r = new Response;
    m_pool.start(new Work(QUrl::fromPercentEncoding(id.toUtf8()), requestedSize, r->asked()));
    return r;
}

QUrl ThumbnailProvider::urlFor(const QString &path)
{
    if (path.isEmpty())
        return {};
    return QUrl(QStringLiteral("image://thumb/") + QString::fromLatin1(QUrl::toPercentEncoding(path)));
}
