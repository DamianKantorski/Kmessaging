#include "outbox.h"

#include "client.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QMimeDatabase>
#include <QMutex>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUuid>

#include <cmath>

Q_LOGGING_CATEGORY(lcOutbox, "whatevr.outbox")

using namespace Qt::StringLiterals;

namespace {

// photo limits in pixels, video boxes (long x short side), per quality
constexpr double kPhotoPixels[] = {4.0e6, 12.0e6};
constexpr int kVideoBox[][2] = {{1280, 720}, {1920, 1080}};
constexpr int kJpegQuality[] = {82, 90};

// the video encoder, found once: probing runs ffmpeg a few times
QMutex s_probeLock;  // one probe at a time
QMutex s_resultLock; // the result, read by the UI
QString s_encoder = u"?"_s;
QString s_vaapiDevice;

QString tool(const QString &name)
{
    return QStandardPaths::findExecutable(name);
}

// runs a program to its end; false on failure or timeout
bool run(const QString &program, const QStringList &args, QByteArray *out = nullptr, int timeoutMs = 30000)
{
    QProcess p;
    p.start(program, args);
    if (!p.waitForStarted(5000))
        return false;
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(1000);
        return false;
    }
    if (out)
        *out = p.readAllStandardOutput();
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

QString probeEncoder()
{
    const QString ffmpeg = tool(u"ffmpeg"_s);
    if (ffmpeg.isEmpty())
        return {};
    QByteArray list;
    run(ffmpeg, {u"-hide_banner"_s, u"-encoders"_s}, &list);
    const auto has = [&](const char *name) { return list.contains(QByteArray(" ") + name + " "); };
    // a listed encoder may still not work (no GPU, no driver): encode a few
    // frames to be sure
    const QStringList input{u"-f"_s, u"lavfi"_s, u"-i"_s, u"color=c=black:s=320x240:r=10:d=0.5"_s};
    const QStringList quiet{u"-hide_banner"_s, u"-nostdin"_s, u"-v"_s, u"error"_s};
    const QStringList sink{u"-f"_s, u"null"_s, u"-"_s};
    // WHATEVR_KDE_VIDEO_ENCODER=nvenc|vaapi|x264 picks one
    const QString force = qEnvironmentVariable("WHATEVR_KDE_VIDEO_ENCODER").toLower();

    if ((force.isEmpty() || force == u"nvenc") && has("h264_nvenc")
        && run(ffmpeg, quiet + input + QStringList{u"-c:v"_s, u"h264_nvenc"_s} + sink, nullptr, 20000))
        return u"NVENC"_s;
    if ((force.isEmpty() || force == u"vaapi") && has("h264_vaapi")) {
        const auto nodes = QDir(u"/dev/dri"_s).entryInfoList({u"renderD*"_s}, QDir::System | QDir::Files, QDir::Name);
        for (const QFileInfo &node : nodes) {
            const QStringList args = quiet + QStringList{u"-vaapi_device"_s, node.filePath()} + input
                + QStringList{u"-vf"_s, u"format=nv12,hwupload"_s, u"-c:v"_s, u"h264_vaapi"_s} + sink;
            if (run(ffmpeg, args, nullptr, 20000)) {
                QMutexLocker l(&s_resultLock);
                s_vaapiDevice = node.filePath();
                return u"VA-API"_s;
            }
        }
    }
    if (has("libx264"))
        return u"x264"_s;
    if (has("libopenh264"))
        return u"OpenH264"_s;
    return {};
}

// blocking; call from a worker thread
QString encoder()
{
    QMutexLocker probe(&s_probeLock);
    {
        QMutexLocker l(&s_resultLock);
        if (s_encoder != u"?")
            return s_encoder;
    }
    const QString found = probeEncoder();
    qCInfo(lcOutbox) << "video encoder:" << (found.isEmpty() ? u"none (no ffmpeg or no H.264 encoder)"_s : found);
    QMutexLocker l(&s_resultLock);
    s_encoder = found;
    return found;
}

QStringList encoderArgs(const QString &enc, int quality)
{
    static const char *const crf[] = {"24", "22", "20"}; // x264
    static const char *const cq[] = {"26", "23", "21"};  // NVENC and VA-API
    const QString q = QString::fromLatin1(enc == u"x264" ? crf[quality] : cq[quality]);
    if (enc == u"NVENC")
        return {u"-c:v"_s, u"h264_nvenc"_s, u"-preset"_s, u"p5"_s, u"-rc"_s, u"vbr"_s, u"-cq"_s, q,
                u"-b:v"_s, u"0"_s, u"-profile:v"_s, u"high"_s};
    if (enc == u"VA-API")
        return {u"-c:v"_s, u"h264_vaapi"_s, u"-qp"_s, q, u"-profile:v"_s, u"high"_s};
    if (enc == u"OpenH264") {
        static const char *const rate[] = {"2500k", "5000k", "8000k"};
        return {u"-c:v"_s, u"libopenh264"_s, u"-b:v"_s, QString::fromLatin1(rate[quality])};
    }
    return {u"-c:v"_s, u"libx264"_s, u"-preset"_s, u"veryfast"_s, u"-crf"_s, q, u"-profile:v"_s, u"high"_s};
}

struct Probe {
    QString format;
    QString video;
    QString audio;
    int width = 0;
    int height = 0;
    double duration = 0;
};

Probe probeFile(const QString &path)
{
    Probe p;
    const QString ffprobe = tool(u"ffprobe"_s);
    QByteArray out;
    if (ffprobe.isEmpty()
        || !run(ffprobe, {u"-v"_s, u"error"_s, u"-print_format"_s, u"json"_s, u"-show_format"_s, u"-show_streams"_s, path}, &out))
        return p;
    const QJsonObject root = QJsonDocument::fromJson(out).object();
    p.format = root[u"format"].toObject()[u"format_name"].toString();
    p.duration = root[u"format"].toObject()[u"duration"].toString().toDouble();
    for (const auto &v : root[u"streams"].toArray()) {
        const QJsonObject s = v.toObject();
        const QString type = s[u"codec_type"].toString();
        if (type == u"video" && p.video.isEmpty() && s[u"disposition"].toObject()[u"attached_pic"].toInt() == 0) {
            p.video = s[u"codec_name"].toString();
            p.width = s[u"width"].toInt();
            p.height = s[u"height"].toInt();
            int rotation = s[u"tags"].toObject()[u"rotate"].toString().toInt();
            for (const auto &sd : s[u"side_data_list"].toArray())
                if (sd.toObject().contains(u"rotation"))
                    rotation = sd.toObject()[u"rotation"].toInt();
            if (std::abs(rotation) % 180 == 90)
                std::swap(p.width, p.height);
        } else if (type == u"audio" && p.audio.isEmpty()) {
            p.audio = s[u"codec_name"].toString();
        }
    }
    return p;
}

// ffmpeg with -progress on stdout: reports, can be stopped
bool runFfmpeg(const QStringList &args, double duration, const std::atomic_bool &cancelled,
               const std::function<void(double)> &progress, QString *error)
{
    QProcess p;
    p.start(tool(u"ffmpeg"_s), QStringList{u"-hide_banner"_s, u"-nostdin"_s, u"-y"_s, u"-v"_s, u"error"_s,
                                             u"-progress"_s, u"pipe:1"_s, u"-nostats"_s} + args);
    if (!p.waitForStarted(5000)) {
        *error = u"ffmpeg did not start"_s;
        return false;
    }
    QByteArray pending;
    const auto readProgress = [&] {
        pending += p.readAllStandardOutput();
        qsizetype nl;
        while ((nl = pending.indexOf('\n')) >= 0) {
            const QByteArray line = pending.left(nl).trimmed();
            pending.remove(0, nl + 1);
            if (line.startsWith("out_time_us=") && duration > 0)
                progress(std::clamp(line.mid(12).toDouble() / 1e6 / duration, 0.0, 1.0));
        }
    };
    while (!p.waitForFinished(200)) {
        if (p.state() == QProcess::NotRunning)
            break;
        if (cancelled) {
            p.kill();
            p.waitForFinished(2000);
            *error = u"cancelled"_s;
            return false;
        }
        readProgress();
    }
    readProgress();
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        *error = QString::fromUtf8(p.readAllStandardError()).trimmed().right(300);
        return false;
    }
    return true;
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

QString Outbox::videoEncoder() const
{
    QMutexLocker l(&s_resultLock);
    return s_encoder;
}

void Outbox::probeVideoEncoder()
{
    QPointer<Outbox> self(this);
    QThreadPool::globalInstance()->start([self] {
        encoder();
        QMetaObject::invokeMethod(qApp, [self] {
            if (self)
                Q_EMIT self->videoEncoderChanged();
        });
    });
}

void Outbox::send(const QString &chatId, const QStringList &paths, const QString &caption,
                  const QString &replyTo, bool asDocument, int quality)
{
    quality = std::clamp(quality, int(Standard), int(Original));
    int index = 0;
    for (const QString &path : paths) {
        Item item;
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
    next();
}

void Outbox::cancel(const QString &chatId)
{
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
        const Prepared prepared = prepare(item, tempDir, *cancelled, progress);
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
        next();
        return;
    }
    if (!prepared.error.isEmpty()) {
        qCWarning(lcOutbox) << item.path << prepared.error;
        Q_EMIT failed(item.chatId, tr("Could not convert %1, sending the original").arg(QFileInfo(item.path).fileName()));
    }

    qCDebug(lcOutbox) << "send" << item.path << "->" << prepared.path << "quality" << item.quality;
    const QVariantMap params{{u"chat_id"_s, item.chatId},
                             {u"path"_s, prepared.path},
                             {u"caption"_s, item.caption},
                             {u"reply_to"_s, item.replyTo},
                             {u"as_document"_s, item.asDocument},
                             {u"key"_s, Client::instance()->newKey()}};
    // the daemon copies the file before it answers: ours can go then
    // (a failed send is shown by Main.qml from Client.requestFailed)
    Client::instance()->call(u"send_media"_s, params, [prepared](const QVariantMap &, const QVariantMap &) {
        if (prepared.temp)
            QFile::remove(prepared.path);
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
    if (shown && pixels <= limit)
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
    const QString enc = encoder();
    if (tool(u"ffmpeg"_s).isEmpty() || tool(u"ffprobe"_s).isEmpty())
        return asIs; // nothing to convert with: as before, the file as it is
    const Probe p = probeFile(item.path);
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
    const bool keepVideo = fits && (original || p.video == u"h264");
    const bool aacOrNone = p.audio.isEmpty() || p.audio == u"aac";
    if (keepVideo && mp4 && aacOrNone)
        return asIs;

    const QStringList audio = p.audio.isEmpty() ? QStringList{}
        : aacOrNone ? QStringList{u"-c:a"_s, u"copy"_s}
                    : QStringList{u"-c:a"_s, u"aac"_s, u"-b:a"_s, item.quality == Standard ? u"128k"_s : u"160k"_s};
    const QStringList streams{u"-map"_s, u"0:v:0"_s, u"-map"_s, u"0:a:0?"_s, u"-dn"_s, u"-sn"_s,
                              u"-map_metadata"_s, u"-1"_s, u"-map_chapters"_s, u"-1"_s};
    const QStringList tail{u"-movflags"_s, u"+faststart"_s, u"-f"_s, u"mp4"_s};
    const QString out = tempFile(tempDir, u".mp4"_s);
    QString error;

    if (keepVideo) {
        // the same picture, only a new container (and AAC audio)
        QStringList args{u"-i"_s, item.path};
        args << streams << u"-c:v"_s << u"copy"_s;
        if (p.video == u"hevc")
            args << u"-tag:v"_s << u"hvc1"_s; // Apple's players want this tag
        args << audio << tail << out;
        if (runFfmpeg(args, p.duration, cancelled, progress, &error))
            return {out, true, {}};
        if (error == u"cancelled")
            return {out, true, error};
        qCInfo(lcOutbox) << "remux failed, transcoding:" << error;
    }

    // a new picture: scaled into the box (portrait too), even sizes for H.264
    QString scale;
    if (original) {
        scale = u"scale=trunc(iw/2)*2:trunc(ih/2)*2"_s;
    } else {
        const int w = kVideoBox[item.quality][0], h = kVideoBox[item.quality][1];
        scale = u"scale='if(gte(iw,ih),min(%1,iw),min(%2,iw))':'if(gte(iw,ih),min(%2,ih),min(%1,ih))'"
                ":force_original_aspect_ratio=decrease:force_divisible_by=2"_s.arg(w).arg(h);
    }
    const auto transcode = [&](const QString &encName) {
        QStringList args;
        QString vaapi;
        {
            QMutexLocker l(&s_resultLock);
            vaapi = s_vaapiDevice;
        }
        if (encName == u"VA-API")
            args << u"-vaapi_device"_s << vaapi;
        args << u"-i"_s << item.path << streams;
        args << u"-vf"_s << scale + (encName == u"VA-API" ? u",format=nv12,hwupload"_s : u",format=yuv420p"_s);
        args << encoderArgs(encName, item.quality) << audio << tail << out;
        return runFfmpeg(args, p.duration, cancelled, progress, &error);
    };
    if (enc.isEmpty())
        return {item.path, false, u"no H.264 encoder in ffmpeg"_s};
    if (transcode(enc))
        return {out, true, {}};
    if (error == u"cancelled")
        return {out, true, error};
    // a hardware encoder can refuse a file (size, bit depth): the software one won't
    if (enc != u"x264" && !tool(u"ffmpeg"_s).isEmpty()) {
        qCInfo(lcOutbox) << enc << "failed, trying x264:" << error;
        if (transcode(u"x264"_s))
            return {out, true, {}};
    }
    QFile::remove(out);
    return {item.path, false, error};
}
