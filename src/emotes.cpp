#include "emotes.h"

#include "media.h"
#include "service.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>
#include <QThreadPool>
#include <QUrl>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>

Q_LOGGING_CATEGORY(lcEmotes, "kmessaging.emotes")

using namespace Qt::StringLiterals;

namespace
{
const QString kGaduGadu = u"62fa9fd6afff405c2357ad6d"_s;
constexpr int kMaxEmotes = 1000;
constexpr qint64 kMaxFile = 5 * 1024 * 1024;
constexpr int kParallel = 6;
// WhatsApp takes no larger animated sticker, nor another size
constexpr qint64 kMaxSticker = 500 * 1024;
// Telegram's: that large and that long
constexpr qint64 kMaxWebm = 256 * 1024;
constexpr double kMaxSeconds = 2.95;
constexpr int kCanvas = 512;
// a face is as high in 7TV's 4x pictures, and that high in the canvas
constexpr int kFace = 128, kFaceInCanvas = 224;
// in the files made here, with the emote's size after it (264x128)
constexpr char kMark[] = "kmessaging-emote";

QString folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/emotes"_s;
}

// 7TV's ids: 24 hex digits (old) or 26 letters and digits (new); they are
// folder and file names here too, so nothing else is let through
bool idOk(const QString &id)
{
    static const QRegularExpression ok(u"^[0-9A-Za-z]{24,26}$"_s);
    return ok.match(id).hasMatch();
}

// the canvas' side in the emote's own pixels: the same for all, so that faces
// come out equally large, but for those too wide for it
double canvasSide(int width, int height)
{
    return std::max({double(kCanvas) * kFace / kFaceInCanvas, double(width), double(height)});
}

// the emote in the middle of the canvas, the rest transparent
QString onCanvas(int width, int height)
{
    const double k = kCanvas / canvasSide(width, height);
    return u"format=bgra,scale=%1:%2,pad=%3:%3:(ow-iw)/2:(oh-ih)/2:color=black@0"_s
        .arg(std::max(1, int(std::lround(width * k)))).arg(std::max(1, int(std::lround(height * k)))).arg(kCanvas);
}

QByteArray sizeText(int width, int height)
{
    return QByteArray::number(width) + 'x' + QByteArray::number(height) + ';';
}

double gifSeconds(const QString &path)
{
    QImageReader r(path);
    double ms = 0;
    while (r.canRead() && !r.read().isNull())
        ms += r.nextImageDelay();
    return ms / 1000;
}

// The mark in a WebP: an EXIF chunk holding JSON, where WhatsApp's stickers
// have their pack's name
bool markWebp(const QString &path, int width, int height)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadWrite))
        return false;
    QByteArray d = f.readAll();
    if (d.size() < 30 || !d.startsWith("RIFF") || d.mid(8, 8) != "WEBPVP8X")
        return false;
    const QByteArray json = QByteArray(R"({"sticker-pack-id":"kmessaging.emotes","sticker-pack-name":"Kmessaging","sticker-pack-publisher":"7TV",")")
        + kMark + R"(":")" + sizeText(width, height) + R"("})";
    const auto le32 = [](qsizetype n) {
        QByteArray b(4, 0);
        qToLittleEndian(quint32(n), b.data());
        return b;
    };
    QByteArray exif = QByteArray::fromHex("49492a0008000000010041570700") + le32(json.size()) + QByteArray::fromHex("16000000") + json;
    const qsizetype size = exif.size();
    if (size % 2)
        exif.append('\0');
    d[20] = char(uchar(d[20]) | 0x08);
    d += "EXIF" + le32(size) + exif;
    d.replace(4, 4, le32(d.size() - 8));
    return f.seek(0) && f.write(d) == d.size();
}

// WhatsApp's stickers, and Telegram's that don't move
bool makeWebp(const QString &in, const QString &out, int width, int height, bool animated, QString *error)
{
    // smaller until it fits: quality first, then fewer pictures a second
    struct Try {
        const char *quality;
        int rate;
    };
    bool ok = false;
    for (const auto &[quality, rate] : {Try{"80", 0}, {"50", 0}, {"40", 15}, {"30", 10}, {"20", 8}}) {
        media::Job job;
        job.input = in;
        job.output = out;
        job.format = "webp";
        job.formatOptions = {{"loop", "0"}};
        job.videoFilter = (rate ? u"fps=%1,"_s.arg(rate) : QString()) + onCanvas(width, height);
        job.videoEncoder = animated ? "libwebp_anim" : "libwebp";
        job.videoOptions = {{"lossless", "0"}, {"quality", quality}};
        std::atomic_bool never{false};
        ok = media::run(job, never, [](double) {}, error) && QFileInfo(out).size() > 0 && markWebp(out, width, height);
        if (!ok || QFileInfo(out).size() <= kMaxSticker)
            break;
    }
    return ok;
}

// Telegram's moving ones: VP9 with transparency, 30 pictures a second, 3 s.
// A longer emote plays faster, up to twice; what is still over is cut off
bool makeWebm(const QString &in, const QString &out, int width, int height, QString *error)
{
    const double seconds = gifSeconds(in);
    const double speed = std::clamp(seconds / kMaxSeconds, 1.0, 2.0);
    bool ok = false;
    for (const char *crf : {"24", "34", "44", "56"}) {
        media::Job job;
        job.input = in;
        job.output = out;
        job.format = "webm";
        job.metadata = {{"title", QByteArray(kMark) + ' ' + sizeText(width, height)}};
        job.videoFilter = u"setpts=PTS/%1,fps=30,select='lt(t,%2)',"_s.arg(speed, 0, 'f', 4).arg(kMaxSeconds)
            + onCanvas(width, height) + u",format=yuva420p"_s;
        job.videoEncoder = "libvpx-vp9";
        // (select, as trim ends the input early, which counts as an error here;
        // alternate reference frames can't have an alpha channel)
        job.videoOptions = {{"b", "0"}, {"crf", crf}, {"auto-alt-ref", "0"}, {"deadline", "realtime"}, {"cpu-used", "8"}};
        std::atomic_bool never{false};
        ok = media::run(job, never, [](double) {}, error) && QFileInfo(out).size() > 0;
        if (!ok || QFileInfo(out).size() <= kMaxWebm)
            break;
    }
    return ok;
}

// the same picture with the mark
bool makePng(const QString &in, const QString &out, int width, int height)
{
    QImage i(in);
    i.setText(QString::fromLatin1(kMark), QString::fromLatin1(sizeText(width, height)));
    return !i.isNull() && i.save(out, "PNG");
}
}

Emotes::Emotes(QObject *parent)
    : QObject(parent)
{
}

Emotes::Set Emotes::load(const QString &id)
{
    Set s;
    QFile f(folder() + u'/' + id + u"/set.json"_s);
    if (!idOk(id) || !f.open(QIODevice::ReadOnly))
        return s;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    s.id = id;
    s.name = o.value(u"name"_s).toString();
    const QJsonArray list = o.value(u"emotes"_s).toArray();
    for (const QJsonValue &v : list) {
        const QJsonObject e = v.toObject();
        const bool animated = e.value(u"animated"_s).toBool();
        const QString eid = e.value(u"id"_s).toString();
        if (idOk(eid))
            s.emotes.append({eid, e.value(u"name"_s).toString(), eid + (animated ? u".gif"_s : u".png"_s), animated,
                             e.value(u"width"_s).toInt(), e.value(u"height"_s).toInt()});
    }
    return s;
}

const Emotes::Set &Emotes::set(const QString &id) const
{
    auto it = m_loaded.find(id);
    if (it == m_loaded.end())
        it = m_loaded.insert(id, load(id));
    return *it;
}

QVariantList Emotes::sets() const
{
    QVariantList out;
    const QFileInfoList dirs = QDir(folder()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time | QDir::Reversed);
    for (const QFileInfo &d : dirs) {
        const Set &s = set(d.fileName());
        if (s.id.isEmpty() || s.emotes.isEmpty())
            continue;
        out.append(QVariantMap{{u"id"_s, s.id},
                               {u"name"_s, s.id == kGaduGadu ? u"Gadu-Gadu"_s : s.name},
                               {u"count"_s, int(s.emotes.size())},
                               {u"cover"_s, QUrl::fromLocalFile(d.filePath() + u'/' + s.emotes.first().file)}});
    }
    return out;
}

bool Emotes::hasGaduGadu() const
{
    return !set(kGaduGadu).emotes.isEmpty();
}

QVariantList Emotes::emotes(const QString &id, const QString &search) const
{
    QVariantList out;
    const Set &s = set(id);
    const QString wanted = search.trimmed();
    for (const Emote &e : s.emotes) {
        if (!wanted.isEmpty() && !e.name.contains(wanted, Qt::CaseInsensitive))
            continue;
        out.append(QVariantMap{{u"id"_s, e.id},
                               {u"name"_s, e.name},
                               {u"source"_s, QUrl::fromLocalFile(folder() + u'/' + s.id + u'/' + e.file)},
                               {u"animated"_s, e.animated},
                               {u"width"_s, e.width},
                               {u"height"_s, e.height}});
    }
    return out;
}

double Emotes::progress() const
{
    return m_set.emotes.isEmpty() ? 0 : double(m_done) / double(m_set.emotes.size());
}

QNetworkReply *Emotes::get(const QUrl &url)
{
    if (!m_net) {
        m_net = new QNetworkAccessManager(this);
        m_net->setRedirectPolicy(QNetworkRequest::SameOriginRedirectPolicy);
    }
    QNetworkRequest r(url);
    r.setHeader(QNetworkRequest::UserAgentHeader, QByteArray("Kmessaging/" KMESSAGING_VERSION));
    r.setTransferTimeout(30000);
    QNetworkReply *reply = m_net->get(r);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > kMaxFile)
            reply->abort();
    });
    return reply;
}

void Emotes::addGaduGadu()
{
    add(kGaduGadu);
}

void Emotes::add(const QString &address)
{
    if (busy())
        return;
    static const QRegularExpression link(u"^(?:https?://)?(?:www\\.|old\\.)?7tv\\.(?:app|io)/(?:v3/)?emote-sets/([0-9A-Za-z]{24,26})/?(?:[?#].*)?$"_s);
    const QString typed = address.trimmed();
    const auto m = link.match(typed);
    const QString id = m.hasMatch() ? m.captured(1) : typed;
    m_set = {};
    m_done = m_missing = 0;
    m_queue.clear();
    if (!idOk(id)) {
        m_error = tr("That isn't the address of an emote set (7tv.app/emote-sets/…).");
        Q_EMIT progressChanged();
        return;
    }
    m_error.clear();
    m_id = id;
    Q_EMIT progressChanged();
    QNetworkReply *r = get(QUrl(u"https://7tv.io/v3/emote-sets/"_s + id));
    m_replies.insert(r, -1);
    connect(r, &QNetworkReply::finished, this, [this, r] {
        r->deleteLater();
        if (m_replies.take(r) != -1 || !busy())   // cancelled
            return;
        if (r->error() != QNetworkReply::NoError)
            return finish(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 404
                              ? tr("There is no such set on 7TV.")
                              : tr("The set couldn't be fetched: %1").arg(r->errorString()));
        gotList(r->readAll());
    });
}

void Emotes::gotList(const QByteArray &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    m_set.id = m_id;
    m_set.name = o.value(u"name"_s).toString(m_id).left(80);
    const QJsonArray list = o.value(u"emotes"_s).toArray();
    for (const QJsonValue &v : list) {
        const QJsonObject e = v.toObject(), data = e.value(u"data"_s).toObject();
        const QString id = e.value(u"id"_s).toString();
        if (!idOk(id) || m_set.emotes.size() >= kMaxEmotes)
            continue;
        const bool animated = data.value(u"animated"_s).toBool();
        const QString file = animated ? u"4x.gif"_s : u"4x.png"_s;
        const QJsonArray files = data.value(u"host"_s).toObject().value(u"files"_s).toArray();
        for (const QJsonValue &f : files) {
            const QJsonObject i = f.toObject();
            if (i.value(u"name"_s).toString() != file)
                continue;
            m_set.emotes.append({id, e.value(u"name"_s).toString().left(60), id + file.mid(2), animated,
                                 i.value(u"width"_s).toInt(), i.value(u"height"_s).toInt()});
            m_queue.append(int(m_set.emotes.size()) - 1);
            break;
        }
    }
    if (m_set.emotes.isEmpty())
        return finish(tr("That set is empty."));
    if (!QDir().mkpath(folder() + u'/' + m_id))
        return finish(tr("The emotes couldn't be saved in %1.").arg(QDir::toNativeSeparators(folder())));
    Q_EMIT progressChanged();
    fetchNext();
}

void Emotes::fetchNext()
{
    while (m_running < kParallel && !m_queue.isEmpty()) {
        const int i = m_queue.takeFirst();
        const Emote &e = m_set.emotes.at(i);
        const QString path = folder() + u'/' + m_id + u'/' + e.file;
        if (QFileInfo(path).size() > 0) {   // from before
            ++m_done;
            continue;
        }
        ++m_running;
        QNetworkReply *r = get(QUrl(u"https://cdn.7tv.app/emote/"_s + e.id + u"/4x"_s + e.file.mid(e.id.size())));
        m_replies.insert(r, i);
        connect(r, &QNetworkReply::finished, this, [this, r, path] {
            r->deleteLater();
            if (!m_replies.remove(r))   // cancelled
                return;
            --m_running;
            ++m_done;
            const QByteArray data = r->error() == QNetworkReply::NoError ? r->readAll() : QByteArray();
            QSaveFile f(path);
            // a picture by what is in it, whatever the server calls it
            const bool ok = (data.startsWith("GIF8") || data.startsWith("\x89PNG")) && f.open(QIODevice::WriteOnly)
                && f.write(data) == data.size() && f.commit();
            if (!ok) {
                ++m_missing;
                qCInfo(lcEmotes) << "not fetched:" << r->url().toString() << r->errorString();
            }
            Q_EMIT progressChanged();
            fetchNext();
        });
    }
    if (m_running == 0 && m_queue.isEmpty() && busy())
        finish({});
}

void Emotes::finish(const QString &error)
{
    const QString id = m_id, dir = folder() + u'/' + id;
    m_error = error;
    if (error.isEmpty()) {
        // those that came
        m_set.emotes.removeIf([&dir](const Emote &e) { return QFileInfo(dir + u'/' + e.file).size() <= 0; });
        QJsonArray list;
        QStringList files{u"set.json"_s};
        for (const Emote &e : std::as_const(m_set.emotes)) {
            list.append(QJsonObject{{u"id"_s, e.id}, {u"name"_s, e.name}, {u"animated"_s, e.animated},
                                    {u"width"_s, e.width}, {u"height"_s, e.height}});
            files.append(e.file);
        }
        const QJsonObject o{{u"name"_s, m_set.name}, {u"source"_s, QString(u"https://7tv.app/emote-sets/"_s + id)}, {u"emotes"_s, list}};
        QSaveFile f(dir + u"/set.json"_s);
        const QByteArray json = QJsonDocument(o).toJson();
        if (m_set.emotes.isEmpty())
            m_error = tr("The set couldn't be fetched: %1").arg(tr("no picture came"));
        else if (!f.open(QIODevice::WriteOnly) || f.write(json) != json.size() || !f.commit())
            m_error = tr("The emotes couldn't be saved in %1.").arg(QDir::toNativeSeparators(folder()));
        else if (m_missing > 0)
            m_error = tr("%n emote(s) couldn't be fetched; adding the set again tries them once more.", "", m_missing);
        // what the set no longer has
        if (!m_set.emotes.isEmpty()) {
            const QStringList there = QDir(dir).entryList(QDir::Files);
            for (const QString &n : there)
                if (!files.contains(n))
                    QFile::remove(dir + u'/' + n);
        }
    }
    const bool added = error.isEmpty() && !m_set.emotes.isEmpty();
    m_id.clear();
    m_set = {};
    m_queue.clear();
    m_running = m_done = m_missing = 0;
    // an empty folder of one that never came
    if (!added && !id.isEmpty() && !QFileInfo::exists(dir + u"/set.json"_s))
        QDir(dir).removeRecursively();
    m_loaded.remove(id);
    Q_EMIT progressChanged();
    if (added) {
        Q_EMIT setsChanged();
        Q_EMIT setAdded(id);
    }
}

void Emotes::cancel()
{
    if (!busy())
        return;
    const auto replies = m_replies.keys();
    m_replies.clear();   // before aborting: their finished() then does nothing
    for (QNetworkReply *r : replies)
        r->abort();
    finish(u" "_s);
    m_error.clear();
    Q_EMIT progressChanged();
}

void Emotes::remove(const QString &id)
{
    if (!idOk(id) || id == m_id)
        return;
    QDir(folder() + u'/' + id).removeRecursively();
    m_loaded.remove(id);
    Q_EMIT setsChanged();
}

void Emotes::send(const QString &chatId, const QString &setId, const QString &emote, const QString &replyTo)
{
    const Set &s = set(setId);
    const auto it = std::find_if(s.emotes.cbegin(), s.emotes.cend(), [&emote](const Emote &e) { return e.id == emote; });
    if (it == s.emotes.cend())
        return;
    const Emote e = *it;
    const QString path = folder() + u'/' + s.id + u'/' + e.file;
    const QString network = Service::nameForId(chatId);
    const bool whatsapp = network == Service::whatsapp;
    // Telegram's moving stickers are WebM; without the encoder (an FFmpeg
    // built without it) it gets the GIF
    const bool webm = network == Service::telegram && e.animated && media::hasEncoder("libvpx-vp9");
    const bool sticker = whatsapp || webm || (network == Service::telegram && !e.animated);
    if (!sticker && e.animated)
        return deliver(chatId, path, e, replyTo, false);

    // made once: -2, as the first ones were as big as any sticker
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/emotes"_s;
    const QString ext = webm ? u"webm"_s : sticker ? u"webp"_s : u"png"_s;
    const QString out = dir + u'/' + e.id + u"-2."_s + ext;
    Emote sent = e;
    if (sticker)
        sent.width = sent.height = kCanvas;
    if (QFileInfo(out).size() > 0)
        return deliver(chatId, out, sent, replyTo, sticker);
    QDir().mkpath(dir);
    QPointer<Emotes> self(this);
    QThreadPool::globalInstance()->start([self, path, out, ext, e, sent, chatId, replyTo, sticker] {
        const QString part = out + u".%1.part."_s.arg(quintptr(QThread::currentThreadId())) + ext;
        QString error;
        bool ok = ext == "webm"_L1 ? makeWebm(path, part, e.width, e.height, &error)
            : ext == "webp"_L1     ? makeWebp(path, part, e.width, e.height, e.animated, &error)
                                   : makePng(path, part, e.width, e.height);
        ok = ok && (QFile::rename(part, out) || QFileInfo(out).size() > 0);
        QFile::remove(part);
        QMetaObject::invokeMethod(qApp, [self, ok, error, out, sent, chatId, replyTo, sticker] {
            if (!self)
                return;
            if (ok)
                return self->deliver(chatId, out, sent, replyTo, sticker);
            qCWarning(lcEmotes) << "sticker:" << error;
            Q_EMIT self->failed(chatId, tr("The emote couldn't be prepared for sending."));
        });
    });
}

QVariantMap Emotes::shape(const QString &path, const QString &kind) const
{
    if (path.isEmpty() || (kind != "sticker"_L1 && kind != "gif"_L1 && kind != "image"_L1))
        return {};
    if (const auto it = m_shapes.constFind(path); it != m_shapes.cend())
        return *it;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))   // not here yet: asked again when it is
        return {};
    QSize size;
    if (f.size() <= kMaxFile) {
        const QByteArray head = f.peek(6);
        if (head.startsWith("GIF8")) {
            // no mark there: any GIF of an emote's size
            size = QImageReader(path).size();
            if (size.width() > 384 || size.height() > kFace)
                size = {};
        } else if (head.startsWith("RIFF") || head.startsWith("\x89PNG") || head.startsWith("\x1A\x45\xDF\xA3")) {
            const QByteArray data = f.readAll();
            if (const qsizetype at = data.lastIndexOf(kMark); at >= 0) {
                static const QRegularExpression sizeRe(u"^\\D{1,4}(\\d{1,4})x(\\d{1,4});"_s);
                const auto m = sizeRe.match(QString::fromLatin1(data.mid(at + qsizetype(strlen(kMark)), 16)));
                size = QSize(m.captured(1).toInt(), m.captured(2).toInt());
            }
        }
    }
    QVariantMap out;
    if (size.width() > 0 && size.height() > 0 && size.width() <= 1024 && size.height() <= 1024)
        out = {{u"width"_s, size.width()}, {u"height"_s, size.height()},
               {u"canvas"_s, kind == "sticker"_L1 ? canvasSide(size.width(), size.height()) : 0.0}};
    m_shapes.insert(path, out);
    return out;
}

void Emotes::deliver(const QString &chatId, const QString &path, const Emote &e, const QString &replyTo, bool sticker)
{
    Service *service = Service::byName(Service::nameForId(chatId));
    if (!service)
        return;
    QVariantMap params{{u"chat_id"_s, chatId}, {u"path"_s, path}, {u"width"_s, e.width}, {u"height"_s, e.height},
                       {u"reply_to"_s, replyTo}, {u"key"_s, Messenger::makeKey()}};
    if (sticker)
        params.insert(u"kind"_s, u"sticker"_s);
    QPointer<Emotes> self(this);
    service->call(u"send_media"_s, params, [self, chatId](const QVariantMap &, const QVariantMap &error) {
        if (!error.isEmpty() && self)
            Q_EMIT self->failed(chatId, error.value(u"message"_s).toString());
    });
}
