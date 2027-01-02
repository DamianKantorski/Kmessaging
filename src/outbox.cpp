#include "outbox.h"

#include "albums.h"

#include "media.h"

#include "service.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QLoggingCategory>
#include <QMimeDatabase>
#include <QMutex>
#include <QPainter>
#include <QPointer>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUuid>

#include <cmath>

Q_LOGGING_CATEGORY(lcOutbox, "whatevr.outbox")

using namespace Qt::StringLiterals;

namespace {

// photo limits in pixels, video boxes (long x short side), per quality
constexpr double kPhotoPixels[] = {4.0e6, 12.0e6};
constexpr int kVideoBox[][2] = {{1280, 720}, {1920, 1080}};
constexpr int kJpegQuality[] = {82, 90};

// the video encoders that work here, in the order they are tried: found
// once, as probing opens each with a few frames
QMutex s_probeLock;  // one probe at a time
QMutex s_resultLock; // the result, read by the UI
bool s_probed = false;
QStringList s_encoders;
QString s_vaapiDevice; // the render node VA-API works on
QString s_qsvDevice;   // and QSV (empty on Windows: its default adapter)

const char *encoderName(const QString &enc)
{
    if (enc == u"NVENC")
        return "h264_nvenc";
    if (enc == u"AMF")
        return "h264_amf";
    if (enc == u"QSV")
        return "h264_qsv";
    if (enc == u"VA-API")
        return "h264_vaapi";
    if (enc == u"MediaCodec")
        return "h264_mediacodec";
    if (enc == u"OpenH264")
        return "libopenh264";
    return "libx264";
}

QByteArray hwDevice(const QString &enc)
{
    if (enc == u"VA-API")
        return "vaapi";
    if (enc == u"QSV")
        return "qsv";
    return {};
}

// the end of the filter chain: frames in the form (and memory) the encoder takes
QString uploadFilter(const QString &enc)
{
    if (enc == u"VA-API")
        return u"format=nv12,hwupload"_s;
    if (enc == u"QSV")
        return u"format=nv12,hwupload=extra_hw_frames=64"_s;
    if (enc == u"MediaCodec")
        return u"format=nv12"_s;
    return u"format=yuv420p"_s;
}

media::Options encoderOptions(const QString &enc, int quality)
{
    static const char *const crf[] = {"24", "22", "20"}; // x264
    static const char *const cq[] = {"26", "23", "21"};  // NVENC, QSV, VA-API, AMF
    const QByteArray q(enc == u"x264" ? crf[quality] : cq[quality]);
    if (enc == u"NVENC")
        return {{"preset", "p5"}, {"rc", "vbr"}, {"cq", q}, {"b", "0"}, {"profile", "high"}};
    if (enc == u"AMF")
        return {{"usage", "transcoding"}, {"quality", "quality"}, {"rc", "cqp"}, {"qp_i", q}, {"qp_p", q},
                {"qp_b", q}, {"profile", "high"}};
    if (enc == u"QSV")
        return {{"preset", "medium"}, {"global_quality", q}, {"profile", "high"}};
    if (enc == u"VA-API")
        return {{"qp", q}, {"profile", "high"}};
    if (enc == u"MediaCodec") {
        // (a phone's encoder keeps to a rate, few to a quality)
        static const char *const rate[] = {"3500k", "7000k", "12000k"};
        return {{"b", rate[quality]}, {"bitrate_mode", "vbr"}, {"g", "60"}};
    }
    if (enc == u"OpenH264") {
        static const char *const rate[] = {"2500k", "5000k", "8000k"};
        return {{"b", rate[quality]}};
    }
    return {{"preset", "veryfast"}, {"crf", q}, {"profile", "high"}};
}

// the same at a rate to keep to, for a file that must not get larger than that
media::Options rateOptions(const QString &enc, int bitrate)
{
    const QByteArray b = QByteArray::number(bitrate), buffer = QByteArray::number(qint64(bitrate) * 2);
    if (enc == u"NVENC")
        return {{"preset", "p5"}, {"rc", "vbr"}, {"b", b}, {"maxrate", b}, {"bufsize", buffer}, {"profile", "high"}};
    if (enc == u"AMF")
        return {{"usage", "transcoding"}, {"quality", "quality"}, {"rc", "vbr_peak"}, {"b", b}, {"maxrate", b},
                {"bufsize", buffer}, {"profile", "high"}};
    if (enc == u"QSV")
        return {{"preset", "medium"}, {"b", b}, {"maxrate", b}, {"bufsize", buffer}, {"profile", "high"}};
    if (enc == u"VA-API")
        return {{"rc_mode", "VBR"}, {"b", b}, {"maxrate", b}, {"bufsize", buffer}, {"profile", "high"}};
    if (enc == u"MediaCodec")
        return {{"b", b}, {"bitrate_mode", "cbr"}, {"g", "60"}};
    if (enc == u"OpenH264")
        return {{"b", b}};
    return {{"preset", "veryfast"}, {"b", b}, {"maxrate", b}, {"bufsize", buffer}, {"profile", "high"}};
}

// NVENC (NVIDIA), AMF (AMD), QSV (Intel), VA-API (Intel, AMD on Linux),
// MediaCodec (a phone's own), then
// software; each listed only if it encodes a few frames here (built in is
// not working: no GPU, no driver). KMESSAGING_VIDEO_ENCODER=nvenc|amf|qsv|
// vaapi|mediacodec|x264 keeps one hardware encoder (and software as the fallback).
QStringList probeEncoders(QString *vaapiNode, QString *qsvNode)
{
    QStringList found;
    const QString force = qEnvironmentVariable("KMESSAGING_VIDEO_ENCODER").toLower();
    const auto wanted = [&](const char *name) { return force.isEmpty() || force == QLatin1String(name); };
    const auto works = [&](const QString &enc, const QString &node) {
        return media::hasEncoder(encoderName(enc))
            && media::encoderWorks(encoderName(enc), uploadFilter(enc), encoderOptions(enc, 0), hwDevice(enc), node);
    };
#ifdef Q_OS_WIN
    const QStringList nodes{QString()}; // the default adapter
#else
    QStringList nodes;
    for (const QFileInfo &node : QDir(u"/dev/dri"_s).entryInfoList({u"renderD*"_s}, QDir::System | QDir::Files, QDir::Name))
        nodes << node.filePath();
#endif

    if (wanted("nvenc") && works(u"NVENC"_s, {}))
        found << u"NVENC"_s;
    if (wanted("amf") && works(u"AMF"_s, {}))
        found << u"AMF"_s;
    if (wanted("qsv")) {
        for (const QString &node : nodes) {
            if (works(u"QSV"_s, node)) {
                *qsvNode = node;
                found << u"QSV"_s;
                break;
            }
        }
    }
#ifndef Q_OS_WIN
    if (wanted("vaapi")) {
        for (const QString &node : nodes) {
            if (works(u"VA-API"_s, node)) {
                *vaapiNode = node;
                found << u"VA-API"_s;
                break;
            }
        }
    }
#endif
    if (wanted("mediacodec") && works(u"MediaCodec"_s, {}))
        found << u"MediaCodec"_s;
    if (media::hasEncoder("libx264"))
        found << u"x264"_s;
    else if (media::hasEncoder("libopenh264"))
        found << u"OpenH264"_s;
    return found;
}

// blocking; call from a worker thread
QStringList encoders()
{
    QMutexLocker probe(&s_probeLock);
    {
        QMutexLocker l(&s_resultLock);
        if (s_probed)
            return s_encoders;
    }
    QString vaapi, qsv;
    const QStringList found = probeEncoders(&vaapi, &qsv);
    qCInfo(lcOutbox) << "video encoders:" << (found.isEmpty() ? QStringList{u"none (no H.264 encoder)"_s} : found);
    QMutexLocker l(&s_resultLock);
    s_encoders = found;
    s_vaapiDevice = vaapi;
    s_qsvDevice = qsv;
    s_probed = true;
    return found;
}

QString tempFile(const QString &dir, const QString &suffix)
{
    return dir + u'/' + QUuid::createUuid().toString(QUuid::WithoutBraces) + suffix;
}

} // namespace

Outbox::Outbox(QObject *parent)
    : QObject(parent)
{
    m_tempDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/outgoing"_s;
    // left behind by a crash or a kill: nothing waits for them any more
    QDir(m_tempDir).removeRecursively();
    QDir().mkpath(m_tempDir);
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        m_queue.clear();
        if (m_cancel)
            *m_cancel = true;
    });
}

Outbox::~Outbox()
{
    if (m_cancel)
        *m_cancel = true;
}

QStringList Outbox::videoEncoders() const
{
    QMutexLocker l(&s_resultLock);
    return s_encoders;
}

bool Outbox::videoEncodersProbed() const
{
    QMutexLocker l(&s_resultLock);
    return s_probed;
}

void Outbox::probeVideoEncoder()
{
    QPointer<Outbox> self(this);
    QThreadPool::globalInstance()->start([self] {
        encoders();
        QMetaObject::invokeMethod(qApp, [self] {
            if (self)
                Q_EMIT self->videoEncodersChanged();
        });
    });
}

void Outbox::askLength(const QString &path)
{
    if (m_lengths.contains(path))
        return;
    m_lengths.insert(path, 0.0);
    QPointer<Outbox> self(this);
    QThreadPool::globalInstance()->start([self, path] {
        const double seconds = media::probe(path).duration;
        QMetaObject::invokeMethod(qApp, [self, path, seconds] {
            if (!self)
                return;
            self->m_lengths.insert(path, seconds);
            Q_EMIT self->lengthsChanged();
        });
    });
}

bool Outbox::tooLong(double maxSize, double seconds) const
{
    return maxSize > 0 && seconds > 0 && media::fitInto(qint64(maxSize), seconds, 192000).bitrate == 0;
}

void Outbox::send(const QString &chatId, const QStringList &paths, const QString &caption,
                  const QString &replyTo, bool asDocument, int quality, bool together)
{
    quality = std::clamp(quality, int(Standard), int(Original));
    QList<QStringList> groups;
    if (together && !asDocument)
        groups = albumsOf(paths);
    else
        for (const QString &path : paths)
            groups << QStringList{path};
    int index = 0;
    for (const QStringList &group : std::as_const(groups)) {
        for (const QString &path : group) {
            Item item;
            if (group.size() > 1) {
                item.album = &path == &group.first() ? ++m_lastAlbum : m_lastAlbum;
                item.lastOfAlbum = &path == &group.last();
            }
            item.chatId = chatId;
            item.path = path;
            item.caption = index == 0 ? caption : QString();
            item.replyTo = index == 0 ? replyTo : QString();
            item.asDocument = asDocument;
            item.quality = quality;
            item.index = index++;
            item.count = int(paths.size());
            m_queue.append(item);
        }
    }
    next();
}

void Outbox::dropAlbum(int album)
{
    for (const Prepared &p : m_albums.take(album).files)
        if (p.temp)
            QFile::remove(p.path);
}

void Outbox::sendAlbum(const Item &last)
{
    const Album album = m_albums.take(last.album);
    QVariantList files;
    for (const Prepared &p : album.files)
        files << QVariantMap{{u"path"_s, p.path}, {u"width"_s, p.size.width()}, {u"height"_s, p.size.height()}};
    const auto clean = [album] {
        for (const Prepared &p : album.files)
            if (p.temp)
                QFile::remove(p.path);
    };
    Service *service = Service::byName(Service::nameForId(last.chatId));
    if (!service) {
        clean();
        return;
    }
    QPointer<Outbox> self(this);
    const QString chatId = last.chatId;
    service->call(u"send_album"_s,
                  {{u"chat_id"_s, chatId}, {u"files"_s, files}, {u"caption"_s, album.caption},
                   {u"reply_to"_s, album.replyTo}, {u"key"_s, Messenger::makeKey()}},
                  [clean, self, chatId](const QVariantMap &, const QVariantMap &error) {
                      clean();
                      if (!error.isEmpty() && self)
                          Q_EMIT self->failed(chatId, error.value(u"message"_s).toString());
                  });
}

void Outbox::cancel(const QString &chatId)
{
    for (const Item &i : std::as_const(m_queue))
        if (i.chatId == chatId && i.album)
            dropAlbum(i.album);
    m_queue.removeIf([&](const Item &i) { return i.chatId == chatId; });
    if (m_current == chatId && m_cancel)
        *m_cancel = true;
    if (m_preparing.remove(chatId))
        Q_EMIT preparingChanged();
}

void Outbox::setProgress(const QString &chatId, const QVariantMap &state)
{
    if (state.isEmpty())
        m_preparing.remove(chatId);
    else
        m_preparing.insert(chatId, state);
    Q_EMIT preparingChanged();
}

// of a picture or a video as it is seen (turned as the camera was held); 0x0
// for anything else
static QSize shownSize(const QString &path)
{
    const QString mime = QMimeDatabase().mimeTypeForFile(path).name();
    if (mime.startsWith(u"image/")) {
        const QImageReader reader(path);
        const QSize size = reader.size();
        if (size.isValid())
            return reader.transformation() & QImageIOHandler::TransformationRotate90 ? size.transposed() : size;
    } else if (mime.startsWith(u"video/")) {
        if (const media::Info p = media::probe(path); p.ok && p.width > 0 && p.height > 0)
            return {p.width, p.height};
    }
    return {0, 0};
}

void Outbox::next()
{
    if (m_busy || m_queue.isEmpty())
        return;
    const Item item = m_queue.takeFirst();
    m_busy = true;
    m_current = item.chatId;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    const QVariantMap base{{u"name"_s, QFileInfo(item.path).fileName()},
                           {u"index"_s, item.index},
                           {u"count"_s, item.count}};
    QVariantMap state = base;
    state.insert(u"fraction"_s, -1.0);
    setProgress(item.chatId, state);

    // how large a file the network takes, asked first: it would refuse a
    // larger one after all the work
    Service *service = Service::byName(Service::nameForId(item.chatId));
    const QString mime = QMimeDatabase().mimeTypeForFile(item.path).name();
    QString kind = item.asDocument ? QString() : mime.section(u'/', 0, 0);
    if (kind != u"video" && kind != u"image" && kind != u"audio")
        kind = u"file"_s;
    if (!service) {
        start(item);
        return;
    }
    QPointer<Outbox> self(this);
    const auto answered = std::make_shared<bool>(false);
    const auto go = [self, item, answered](qint64 maxSize) {
        if (!self || std::exchange(*answered, true))
            return;
        Item known = item;
        known.maxSize = maxSize;
        self->start(known);
    };
    service->call(u"chat_takes"_s, {{u"chat_id"_s, item.chatId}}, [go, kind](const QVariantMap &result, const QVariantMap &) {
        go(result.value(u"sizes"_s).toMap().value(kind).toLongLong());
    });
    // (no answer must not hold the others up)
    QTimer::singleShot(3000, this, [go] { go(0); });
}

void Outbox::start(const Item &item)
{
    const QVariantMap base{{u"name"_s, QFileInfo(item.path).fileName()},
                           {u"index"_s, item.index},
                           {u"count"_s, item.count}};
    QPointer<Outbox> self(this);
    const auto cancelled = m_cancel;
    const QString tempDir = m_tempDir;
    QThreadPool::globalInstance()->start([self, item, cancelled, tempDir, base] {
        // at most a few updates a second reach the UI
        double last = -1;
        const auto progress = [&](double f) {
            if (f - last < 0.01 && f < 1)
                return;
            last = f;
            QMetaObject::invokeMethod(qApp, [self, item, base, f] {
                if (self && self->m_current == item.chatId && self->m_preparing.contains(item.chatId)) {
                    QVariantMap s = base;
                    s.insert(u"fraction"_s, f);
                    self->setProgress(item.chatId, s);
                }
            });
        };
        Prepared prepared = prepare(item, tempDir, *cancelled, progress);
        // how large it is, for the bubble here and at the other end: without
        // it they guess, and a picture is cut to what they guessed
        if (!item.asDocument && !*cancelled)
            prepared.size = shownSize(prepared.path);
        QMetaObject::invokeMethod(qApp, [self, item, prepared] {
            if (self)
                self->finished(item, prepared);
            else if (prepared.temp)
                QFile::remove(prepared.path);
        });
    });
}

void Outbox::finished(const Item &item, const Prepared &prepared)
{
    m_busy = false;
    const bool cancelled = m_cancel && *m_cancel;
    m_cancel.reset();
    m_current.clear();
    const bool more = std::any_of(m_queue.cbegin(), m_queue.cend(), [&](const Item &i) { return i.chatId == item.chatId; });
    if (!more && m_preparing.remove(item.chatId))
        Q_EMIT preparingChanged();

    if (cancelled) {
        if (prepared.temp)
            QFile::remove(prepared.path);
        if (item.album)
            dropAlbum(item.album);
        next();
        return;
    }
    // it would be refused: to be sent as a link instead, if its sender likes
    if (item.maxSize > 0 && QFileInfo(prepared.path).size() > item.maxSize) {
        qCInfo(lcOutbox) << "larger than the network takes:" << item.path << prepared.error;
        if (prepared.temp)
            QFile::remove(prepared.path);
        QString caption = item.caption, replyTo = item.replyTo;
        if (item.album) {
            // the words stay with the rest of the album, if there is any
            Album &album = m_albums[item.album];
            if (album.caption.isEmpty())
                album.caption = caption;
            if (album.replyTo.isEmpty())
                album.replyTo = replyTo;
            caption.clear();
            replyTo.clear();
            if (item.lastOfAlbum && album.files.isEmpty()) {
                caption = album.caption;
                replyTo = album.replyTo;
                m_albums.remove(item.album);
            } else if (item.lastOfAlbum) {
                sendAlbum(item);
            }
        }
        Q_EMIT tooLarge(item.chatId, item.path, caption, replyTo, double(item.maxSize));
        next();
        return;
    }
    if (!prepared.error.isEmpty()) {
        qCWarning(lcOutbox) << item.path << prepared.error;
        Q_EMIT failed(item.chatId, tr("Could not convert %1, sending the original").arg(QFileInfo(item.path).fileName()));
    }

    if (item.album) {
        Album &album = m_albums[item.album];
        album.files << prepared;
        if (!item.caption.isEmpty())
            album.caption = item.caption;
        if (!item.replyTo.isEmpty())
            album.replyTo = item.replyTo;
        if (item.lastOfAlbum)
            sendAlbum(item);
        next();
        return;
    }

    qCDebug(lcOutbox) << "send" << item.path << "->" << prepared.path << "quality" << item.quality;
    const QVariantMap params{{u"chat_id"_s, item.chatId},
                             {u"path"_s, prepared.path},
                             {u"caption"_s, item.caption},
                             {u"reply_to"_s, item.replyTo},
                             {u"as_document"_s, item.asDocument},
                             {u"width"_s, prepared.size.width()},
                             {u"height"_s, prepared.size.height()},
                             {u"key"_s, Messenger::makeKey()}};
    // kmessaging-bridged copies the file before it answers, Telegram answers
    // once the upload is done: ours can go then
    Service *service = Service::byName(Service::nameForId(item.chatId));
    if (!service) {
        if (prepared.temp)
            QFile::remove(prepared.path);
        next();
        return;
    }
    QPointer<Outbox> self(this);
    const QString chatId = item.chatId;
    service->call(u"send_media"_s, params, [prepared, self, chatId](const QVariantMap &, const QVariantMap &error) {
        if (prepared.temp)
            QFile::remove(prepared.path);
        if (!error.isEmpty() && self)
            Q_EMIT self->failed(chatId, error.value(u"message"_s).toString());
    });
    next();
}

Outbox::Prepared Outbox::prepare(const Item &item, const QString &tempDir, const std::atomic_bool &cancelled,
                                 const std::function<void(double)> &progress)
{
    const Prepared asIs{item.path, false, {}};
    if (item.asDocument)
        return asIs;
    const QString mime = QMimeDatabase().mimeTypeForFile(item.path).name();
    if (mime.startsWith(u"image/"))
        return prepareImage(item, mime, tempDir);
    if (mime.startsWith(u"video/"))
        return prepareVideo(item, tempDir, cancelled, progress);
    return asIs;
}

Outbox::Prepared Outbox::prepareImage(const Item &item, const QString &mime, const QString &tempDir)
{
    const Prepared asIs{item.path, false, {}};
    // animations stay animations; Original is the file as it is
    if (item.quality == Original || mime == u"image/gif")
        return asIs;
    QImageReader reader(item.path);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (!reader.canRead() || !size.isValid())
        return asIs; // a format Qt can't read (no plugin): leave it to the daemon
    const double pixels = double(size.width()) * size.height();
    const double limit = kPhotoPixels[item.quality];
    const bool shown = mime == u"image/jpeg" || mime == u"image/png" || mime == u"image/webp";
    const bool tooBig = item.maxSize > 0 && QFileInfo(item.path).size() > item.maxSize;
    if (shown && pixels <= limit && !tooBig)
        return asIs;
    // too big, or a format WhatsApp would show as a file (HEIC, AVIF, TIFF,
    // BMP...): a JPEG, scaled down while decoding where the format allows
    if (pixels > limit) {
        const double s = std::sqrt(limit / pixels);
        reader.setScaledSize(QSize(qMax(1, int(size.width() * s)), qMax(1, int(size.height() * s))));
    }
    QImage image = reader.read();
    if (image.isNull())
        return {item.path, false, reader.errorString()};
    if (image.hasAlphaChannel()) {
        QImage flat(image.size(), QImage::Format_RGB32);
        flat.fill(Qt::white);
        QPainter(&flat).drawImage(0, 0, image);
        image = flat;
    }
    const QString out = tempFile(tempDir, u".jpg"_s);
    QImageWriter writer(out, "jpeg");
    writer.setQuality(kJpegQuality[item.quality]);
    writer.setOptimizedWrite(true);
    writer.setProgressiveScanWrite(true);
    if (!writer.write(image)) {
        QFile::remove(out);
        return {item.path, false, writer.errorString()};
    }
    return {out, true, {}};
}

Outbox::Prepared Outbox::prepareVideo(const Item &item, const QString &tempDir, const std::atomic_bool &cancelled,
                                      const std::function<void(double)> &progress)
{
    const Prepared asIs{item.path, false, {}};
    const QStringList encs = encoders();
    const media::Info p = media::probe(item.path);
    if (!p.ok)
        return asIs; // not something the libraries read: the file as it is
    if (p.video.isEmpty())
        return {item.path, false, u"no video stream"_s};

    const QString ext = QFileInfo(item.path).suffix().toLower();
    const bool mp4 = p.format.contains(u"mp4") && (ext == u"mp4" || ext == u"m4v");
    const bool original = item.quality == Original;
    const int longSide = qMax(p.width, p.height);
    const int shortSide = qMin(p.width, p.height);
    const bool fits = original || (longSide <= kVideoBox[item.quality][0] && shortSide <= kVideoBox[item.quality][1]);
    // Standard and HD send H.264, which every phone plays; Original keeps
    // whatever the video is
    const auto tooBig = [&item](const QString &path) {
        return item.maxSize > 0 && QFileInfo(path).size() > item.maxSize;
    };
    const bool keepVideo = fits && !tooBig(item.path) && (original || p.video == u"h264");
    const bool aacOrNone = p.audio.isEmpty() || p.audio == u"aac";
    if (keepVideo && mp4 && aacOrNone)
        return asIs;

    media::Job job;
    job.input = item.path;
    job.output = tempFile(tempDir, u".mp4"_s);
    job.format = "mp4";
    job.formatOptions = {{"movflags", "+faststart"}};
    job.audio = p.audio.isEmpty() ? media::Job::NoAudio : aacOrNone ? media::Job::CopyAudio : media::Job::AacAudio;
    job.audioBitrate = item.quality == Standard ? 128000 : 160000;
    QString error;

    if (keepVideo) {
        // the same picture, only a new container (and AAC audio)
        media::Job remux = job;
        remux.copyVideo = true;
        if (p.video == u"hevc")
            remux.videoTag = "hvc1"; // Apple's players want this tag
        if (media::run(remux, cancelled, progress, &error)) {
            if (!tooBig(remux.output))
                return {remux.output, true, {}};
            error = u"larger than the network takes"_s;
        }
        if (error == u"cancelled")
            return {remux.output, true, error};
        QFile::remove(remux.output);
        qCInfo(lcOutbox) << "remux failed, transcoding:" << error;
    }

    // a new picture: scaled into the box (portrait too), even sizes for H.264
    const auto scaleFor = [&](const media::Fit &fit) {
        if (original)
            return u"scale=trunc(iw/2)*2:trunc(ih/2)*2"_s;
        int w = kVideoBox[item.quality][0], h = kVideoBox[item.quality][1];
        if (fit.bitrate > 0) {
            w = qMin(w, fit.longSide);
            h = qMin(h, fit.shortSide);
        }
        return media::scaleIntoBox(w, h);
    };
    // A rate to keep to, where the quality alone could make more than the
    // network takes; the quality's own rate is enough for a short one
    constexpr int kUsualRate[] = {3'500'000, 7'000'000, 12'000'000};
    const int sound = job.audio == media::Job::NoAudio ? 0 : 192000;
    const int usual = kUsualRate[item.quality];
    media::Fit fit;
    if (item.maxSize > 0) {
        fit = media::fitInto(item.maxSize, p.duration, sound);
        // too long even for SD. (One that fits as it is goes so, in
        // whatever form)
        if (fit.bitrate == 0 && p.duration > 0)
            return tooBig(item.path) ? Prepared{item.path, false, u"too long to fit in SD"_s} : asIs;
        if (fit.bitrate >= usual) {
            if (tooBig(item.path))
                fit.bitrate = usual;
            else
                fit = {};
        }
    }
    if (encs.isEmpty())
        return {item.path, false, u"no H.264 encoder"_s};
    // the first that works; a hardware encoder can still refuse a file (its
    // size, 10-bit colour): then the next one, software last
    for (const QString &enc : encs) {
        media::Job t = job;
        t.videoEncoder = encoderName(enc);
        t.hwDevice = hwDevice(enc);
        {
            QMutexLocker l(&s_resultLock);
            t.hwNode = enc == u"QSV" ? s_qsvDevice : s_vaapiDevice;
        }
        // again at a lower rate when it came out too large all the same
        media::Fit now = fit;
        qint64 last = 0;
        for (int attempt = 0; attempt < 3; ++attempt) {
            t.videoFilter = scaleFor(now) + u',' + uploadFilter(enc);
            t.videoOptions = now.bitrate > 0 ? rateOptions(enc, now.bitrate) : encoderOptions(enc, item.quality);
            if (!media::run(t, cancelled, progress, &error))
                break;
            const qint64 size = QFileInfo(t.output).size();
            if (!tooBig(t.output))
                return {t.output, true, {}};
            error = u"larger than the network takes"_s;
            const media::Fit limit = media::fitInto(item.maxSize, p.duration, sound);
            if (limit.bitrate == 0)
                break;
            const int before = now.bitrate > 0 ? now.bitrate : limit.bitrate;
            now = media::fitRate(int(qMin<double>(limit.bitrate, before * 0.92 * double(item.maxSize) / double(size))));
            // (an encoder can have a least size for a picture: then SD, which
            // is also the last thing tried)
            if (attempt == 1 || (last > 0 && size > last * 0.95))
                now = {qMax(now.bitrate, 450'000), 854, 480};
            last = size;
        }
        if (error == u"cancelled")
            return {t.output, true, error};
        QFile::remove(t.output);
        qCInfo(lcOutbox) << enc << "failed on" << item.path << ":" << error;
    }
    return {item.path, false, error};
}
