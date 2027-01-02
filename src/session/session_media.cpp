// Files: attachments fetched (decrypted by libsession) into the files
// folder, profile pictures as small squares beside them.
#include "session_p.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPointer>
#include <QThreadPool>
#include <QTimer>

using namespace Qt::StringLiterals;
using namespace sess;

bool sessionJpegCopy(const std::string &from, const std::string &to, std::string &error);

namespace {

// a picture Qt cannot read (HEIC) as a JPEG (session_jpeg.cpp: libvips,
// kept apart from Qt, whose "signals" glib's headers cannot stand)
bool jpegCopy(const QString &from, const QString &to)
{
    const QString part = to + u".part"_s;
    std::string error;
    if (!sessionJpegCopy(QFile::encodeName(from).toStdString(), QFile::encodeName(part).toStdString(), error)) {
        qCInfo(lcSession) << "no JPEG copy of" << from << qs(error);
        QFile::remove(part);
        return false;
    }
    QFile::remove(to);
    return QFile::rename(part, to);
}

} // namespace

void SessionClient::fetchPictures(const sc::Message &m)
{
    // the one in the bubble, or every one of an album's
    const size_t n = isAlbum(m) ? m.attachments.size() : std::min<size_t>(m.attachments.size(), 1);
    for (size_t i = 0; i < n; ++i) {
        if (fetchedItself(m, i, d->filePath(m.id, m.attachments[i])))
            fetchFile(m.id, int(i), nullptr);
        else
            ensureDisplayCopy(m, i);
    }
    // and the one it answers, which the quote shows
    if (m.reply && m.reply->message && !m.reply->message->attachments.empty()) {
        const auto &orig = *m.reply->message;
        const QString path = d->filePath(orig.id, orig.attachments.front());
        const QString mime = attachmentMime(orig.attachments.front(), path);
        const bool wanted = fetchedItself(orig, 0, path);
        if (wanted || (needsDisplayCopy(mime) && !QFileInfo::exists(displayCopyPath(path))))
            d->answers[orig.id].insert(m.id);
        if (wanted)
            fetchFile(orig.id, 0, nullptr);
        else
            ensureDisplayCopy(orig, 0);
    }
}

// a message's file came: its bubble again, and those that quote it
void SessionClient::showAgain(const sc::Message &m)
{
    const QString convo = qs(m.conversation.to_string());
    const auto show = [this, convo](const sc::Message &one) {
        for (Sub &s : m_subs)
            if (s.kind == "messages"_L1 && s.chat == convo && msOf(one.timestamp) >= s.oldestMs) // (not above a gap)
                sendMessage(s, one);
    };
    show(m);
    const QSet<qint64> answers = d->answers.value(m.id);
    for (const qint64 id : answers)
        d->client->message(id, [show](session::Expected<std::optional<sc::Message>> one) {
            if (one && *one)
                show(**one);
        });
}

void SessionClient::ensureDisplayCopy(const sc::Message &m, size_t index)
{
    if (index >= m.attachments.size())
        return;
    const QString path = d->filePath(m.id, m.attachments[index]);
    const QString copy = displayCopyPath(path);
    if (!needsDisplayCopy(attachmentMime(m.attachments[index], path)) || !QFileInfo::exists(path)
        || QFileInfo::exists(copy) || d->converting.contains(path))
        return;
    d->converting.insert(path);
    QPointer<SessionClient> self(this);
    QThreadPool::globalInstance()->start([self, path, copy, msg = m] {
        const bool ok = jpegCopy(path, copy);
        QMetaObject::invokeMethod(qApp, [self, path, ok, msg] {
            if (!self)
                return;
            self->d->converting.remove(path);
            if (ok)
                qCDebug(lcSession) << "attachment" << msg.id << "shown through" << displayCopyPath(path);
            // the bubble again: the picture, or (no copy) the file
            self->showAgain(msg);
        });
    });
}

// A conversation's picture as a file, or "" until there is one: the first
// ask fetches it (libsession decrypts it and keeps its own cache), and the
// rows showing it are sent again once it is here.
QString SessionClient::pictureOf(const QString &convo) const
{
    const auto it = d->convos.find(convo);
    if (it == d->convos.end() && convo == m_sessionId && !convo.isEmpty()) {
        // our own, with no Note to Self to carry it: from our profile, once a run
        const QString path = d->filesDir + u"/picture-self.png"_s;
        if (!d->pictures.contains(path)) {
            d->pictures.insert(path);
            auto *self = const_cast<SessionClient *>(this);
            QTimer::singleShot(0, self, [self, convo, path] { self->fetchPicture(convo, path); });
        }
        return QFileInfo::exists(path) ? path : QString();
    }
    if (it == d->convos.end() || it->second.picture().url.empty())
        return {};
    const QString path = d->picturePath(convo, it->second.picture().url);
    if (QFileInfo::exists(path))
        return path;
    if (!d->pictures.contains(path)) {
        d->pictures.insert(path);
        auto *self = const_cast<SessionClient *>(this);
        QTimer::singleShot(0, self, [self, convo, path] { self->fetchPicture(convo, path); });
    }
    return {};
}

void SessionClient::fetchPicture(const QString &convo, const QString &path)
{
    if (!d->client)
        return;
    d->client->profile_picture(
        sc::ConversationId::parse(sd(convo)),
        [this, convo, path](session::Expected<std::optional<std::vector<std::byte>>> r) {
            if (!r || !*r) {
                if (!r)
                    qCInfo(lcSession) << "no picture for" << convo << errorText(r.error());
                return;
            }
            QImage img;
            img.loadFromData(reinterpret_cast<const uchar *>((*r)->data()), int((*r)->size()));
            if (img.isNull()) {
                qCInfo(lcSession) << "picture for" << convo << "does not decode";
                return;
            }
            // a square, as big as an avatar ever gets
            img = img.scaled(256, 256, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            img = img.copy((img.width() - 256) / 2, (img.height() - 256) / 2, 256, 256);
            if (!img.save(path, "PNG"))
                return;
            // everything that shows it
            for (Sub &s : m_subs) {
                if (s.kind == "chats"_L1 && m_chatsLoaded)
                    fullChats(s);
                else if (s.kind == "chat"_L1 && s.chat == convo)
                    sendChat(s);
                else if (s.kind == "self"_L1 && convo == m_sessionId)
                    sendSelf(s);
                else if (s.kind == "messages"_L1 && (s.chat == convo || convo == m_sessionId))
                    fetchHistory(s.id, int(std::max<uint>(s.limit, 60)), false);
            }
        });
}

// fetches an attachment into the files folder, then shows its message again
void SessionClient::fetchFile(qint64 messageId, int index, Reply reply)
{
    const QString key = QString::number(messageId) + u'/' + QString::number(index);
    if (!d->client || d->fetching.contains(key)) {
        if (reply)
            reply({}, {});
        return;
    }
    d->fetching.insert(key);
    d->client->attachment_data(
        messageId, size_t(index), nullptr,
        [this, messageId, index, key, reply](session::Expected<std::vector<std::byte>> data) {
            d->fetching.remove(key);
            d->client->message(messageId, [this, messageId, index, data = std::move(data), reply](
                                              session::Expected<std::optional<sc::Message>> m) {
                if (!m || !*m || size_t(index) >= (*m)->attachments.size()) {
                    if (reply)
                        reply({}, errorMap(tr("No such message"), u"ERROR_CODE_NOT_FOUND"_s));
                    return;
                }
                const sc::Message &msg = **m;
                if (!data) {
                    qCInfo(lcSession) << "attachment" << messageId << index << "not fetched:" << errorText(data.error());
                    if (reply)
                        reply({}, errorMap(errorText(data.error())));
                } else {
                    QFile f(d->filePath(messageId, msg.attachments[size_t(index)]));
                    qCDebug(lcSession) << "attachment" << messageId << index << "fetched:" << data->size() << "bytes";
                    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
                        f.write(reinterpret_cast<const char *>(data->data()), qint64(data->size()));
                    f.close();
                    if (reply)
                        reply({{u"path"_s, f.fileName()}}, {});
                    ensureDisplayCopy(msg, size_t(index));
                }
                // its bubble again, now with the file (or why not)
                showAgain(msg);
            });
        });
}
