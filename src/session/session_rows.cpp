// libsession's conversations and messages as the rows the views take
// (ChatRow, MessageRow), one part of a row per function.
#include "linkpreviews.h"
#include "session_p.h"

#include <QDateTime>
#include <QFileInfo>
#include <QImageReader>
#include <QMimeDatabase>

#include <session/image/probe.hpp>

using namespace Qt::StringLiterals;
using namespace sess;

namespace sess {

QString attachmentMime(const sc::Attachment &a, const QString &path)
{
    const QString given = a.content_type ? qs(*a.content_type).toLower().trimmed() : QString();
    if (!given.isEmpty() && given != "application/octet-stream"_L1)
        return given;
    QMimeDatabase db;
    QMimeType t;
    if (QFileInfo::exists(path))
        t = db.mimeTypeForFile(path, QMimeDatabase::MatchContent);
    if ((!t.isValid() || t.isDefault()) && a.filename)
        t = db.mimeTypeForFile(qs(*a.filename), QMimeDatabase::MatchExtension);
    return t.isValid() && !t.isDefault() ? t.name() : given;
}

bool shownAsPicture(const QString &mime)
{
    static const QList<QByteArray> readable = QImageReader::supportedMimeTypes();
    // an SVG could be anything (and libsession keeps it a file too)
    return mime.startsWith("image/"_L1) && mime != "image/svg+xml"_L1 && readable.contains(mime.toLatin1());
}

bool needsDisplayCopy(const QString &mime)
{
    static const QStringList heif{u"image/heic"_s, u"image/heif"_s, u"image/heic-sequence"_s,
                                  u"image/heif-sequence"_s, u"image/avif"_s};
    if (!heif.contains(mime) || shownAsPicture(mime))
        return false;
    static const bool heic = session::image::can_decode(session::image::Format::heic);
    static const bool avif = session::image::can_decode(session::image::Format::avif);
    return mime == "image/avif"_L1 ? avif : heic;
}

QString displayCopyPath(const QString &path)
{
    return path + u".jpg"_s;
}

bool fetchedItself(const sc::Message &m, size_t index, const QString &path)
{
    if (index >= m.attachments.size() || m.deleted || QFileInfo::exists(path))
        return false;
    const sc::Attachment &a = m.attachments[index];
    if (a.voice_message || a.availability == sc::AttachmentAvailability::not_found
        || a.availability == sc::AttachmentAvailability::unreadable)
        return false;
    if (a.size && *a.size > 25 * 1024 * 1024)
        return false;
    if (m.gallery_viewable)
        return true;
    // no type given: fetched to see what it is (a picture, most likely); a
    // video for the still in its bubble
    const QString mime = attachmentMime(a, path);
    return mime.isEmpty() || mime.startsWith("video/"_L1) || mime == "application/octet-stream"_L1 || shownAsPicture(mime) || needsDisplayCopy(mime);
}

} // namespace sess

namespace {

// a message as the list's last line, a notification or a quote shows it
QString previewOf(const sc::MessagePreview &p)
{
    if (p.voice_message)
        return SessionClient::tr("🎤 Voice message");
    if (!p.body.empty())
        return qs(p.body);
    if (p.all_images)
        return p.filenames.size() > 1 ? SessionClient::tr("📷 %n photo(s)", "", int(p.filenames.size()))
                                      : SessionClient::tr("📷 Photo");
    if (!p.filenames.empty())
        return u"📄 "_s + qs(p.filenames.front());
    return {};
}

// a message with no text: what its first file is
QString attachmentLabel(const sc::Message &m)
{
    if (m.attachments.empty())
        return {};
    const sc::Attachment &a = m.attachments.front();
    return previewOf(sc::MessagePreview{.body = {},
                                        .filenames = {a.filename.value_or("")},
                                        .outgoing = m.outgoing,
                                        .voice_message = a.voice_message,
                                        .all_images = m.gallery_viewable
                                                      || (m.attachments.size() == 1
                                                          && (shownAsPicture(attachmentMime(a, QString()))
                                                              || needsDisplayCopy(attachmentMime(a, QString()))))});
}

// the row's arm for a file: what the bubble draws it as
v2::Media *mediaArm(const sc::Attachment &a, const QString &mime, v2::MessageRow *row)
{
    if (a.voice_message) {
        row->mutable_voice()->set_played(true);
        return row->mutable_voice()->mutable_media();
    }
    if (shownAsPicture(mime))
        return mime == "image/gif"_L1 ? row->mutable_gif()->mutable_media() : row->mutable_image()->mutable_media();
    if (mime.startsWith("video/"_L1))
        return row->mutable_video()->mutable_media();
    if (mime.startsWith("audio/"_L1))
        return row->mutable_audio()->mutable_media();
    auto *doc = row->mutable_document();
    doc->set_filename(sd(a.filename ? qs(*a.filename) : SessionClient::tr("File")));
    return doc->mutable_media();
}

} // namespace

// ---------------------------------------------------------------- chats

void SessionClient::fillChat(const sc::AnyConversation &c, v2::ChatRow *row) const
{
    const QString id = qs(c.id().to_string());
    row->set_id(sd(chatKey(id)));
    row->set_avatar_path(sd(pictureOf(id)));
    if (id == m_sessionId)
        row->set_name(sd(tr("Note to Self")));
    else
        row->set_name(sd(c.display_name().empty() ? shortId(id) : qs(c.display_name())));
    if (c.dm()) {
        row->set_type(v2::CHAT_TYPE_DIRECT);
        row->set_blockable(!c.dm()->note_to_self);
        row->set_blocked(c.dm()->blocked);
    } else {
        row->set_type(c.group() ? v2::CHAT_TYPE_GROUP : v2::CHAT_TYPE_COMMUNITY);
        // groups and communities come later: shown, not written to
        row->set_read_only(true);
    }
    if (const auto &p = c.last_preview()) {
        auto *pv = row->mutable_preview();
        pv->set_text(sd(previewOf(*p).left(200)));
        pv->set_from_me(p->outgoing);
    }
    row->set_last_ms(msOf(std::chrono::time_point_cast<std::chrono::milliseconds>(c.last_activity())));
    row->set_unread(uint(std::max(0, c.unread())));
    row->set_marked_unread(c.marked_unread());
    row->set_pinned(c.priority() > 0);
    const qint64 muteEnd = qint64(c.mute_until().time_since_epoch().count()) * 1000;
    const bool disabled = c.notifications() == session::config::notify_mode::disabled;
    row->set_muted(disabled || muteEnd > QDateTime::currentMSecsSinceEpoch());
    if (row->muted() && !disabled)
        row->set_mute_end_ms(muteEnd);
    row->set_ephemeral_secs(uint(c.exp_timer().count()));
    // the whole history is in the database: nothing older to ask a phone for
    row->set_history_exhausted(true);
}

// ---------------------------------------------------------------- messages

void SessionClient::fillMessage(const sc::Message &m, v2::MessageRow *row) const
{
    const QString convo = qs(m.conversation.to_string());
    row->set_id(sd(messageKey(m)));
    row->set_chat_id(sd(chatKey(convo)));
    row->set_chat_name(sd(d->convoName(convo)));
    row->set_from_me(m.outgoing);
    row->set_t_ms(msOf(m.timestamp));
    fillSender(m, row);
    fillStatus(m, row);
    if (m.deleted) {
        // nothing of what it said is left: the gap where it was
        row->set_revoked(true);
        row->mutable_text_body();
        return;
    }
    fillReply(m, row);
    fillReactions(m, row);
    row->set_text(sd(qs(m.body)));
    if (m.attachments.empty())
        row->mutable_text_body();
    else
        fillMedia(m, row);
}

void SessionClient::fillSender(const sc::Message &m, v2::MessageRow *row) const
{
    const QString sender = hex(m.sender);
    auto *p = row->mutable_sender();
    p->set_id(sd(chatKey(sender)));
    p->set_name(sd(m.outgoing ? tr("You") : d->convoName(sender)));
    p->set_self(m.outgoing);
    p->set_avatar_path(sd(pictureOf(m.outgoing ? m_sessionId : sender)));
}

void SessionClient::fillReactions(const sc::Message &m, v2::MessageRow *row) const
{
    // a chip per emoji, and who (the tooltip names them)
    for (const sc::Reaction &r : m.reactions) {
        auto *rc = row->add_reaction_counts();
        rc->set_emoji(r.emoji);
        rc->set_count(uint(r.reactors.size()));
        rc->set_mine(r.ours);
        for (const auto &who : r.reactors) {
            const QString id = hex(who);
            const bool self = id == m_sessionId;
            auto *one = row->add_reactions();
            one->set_emoji(r.emoji);
            auto *p = one->mutable_sender();
            p->set_id(sd(chatKey(id)));
            p->set_self(self);
            p->set_name(sd(self ? tr("You") : d->convoName(id)));
        }
    }
}

void SessionClient::fillStatus(const sc::Message &m, v2::MessageRow *row) const
{
    // incoming messages have no send state
    if (!m.send_state)
        return;
    switch (*m.send_state) {
    case sc::SendState::pending:
    case sc::SendState::sending:
    case sc::SendState::uploading:
        row->set_status(v2::MESSAGE_STATUS_PENDING);
        break;
    case sc::SendState::sent:
        row->set_status(v2::MESSAGE_STATUS_SENT);
        break;
    case sc::SendState::failed:
    case sc::SendState::interrupted:
    case sc::SendState::unsendable:
        row->set_status(v2::MESSAGE_STATUS_FAILED);
        row->set_error(sd(*m.send_state == sc::SendState::unsendable ? tr("The file to send is gone")
                                                                     : tr("Not sent")));
        break;
    }
}

void SessionClient::fillReply(const sc::Message &m, v2::MessageRow *row) const
{
    if (!m.reply)
        return;
    const QString convo = qs(m.conversation.to_string());
    auto *q = row->mutable_reply_to();
    if (m.reply->message_id)
        q->set_message_id(sd(messageKey(convo, *m.reply->message_id)));
    const QString author = hex(m.reply->author);
    const bool mine = author == m_sessionId;
    auto *qp = q->mutable_sender();
    qp->set_id(sd(chatKey(author)));
    qp->set_self(mine);
    qp->set_name(sd(mine ? tr("You") : d->convoName(author)));
    // our own copy of what it answers, or why there is none
    if (const auto &orig = m.reply->message) {
        const QString text = orig->body.empty() ? attachmentLabel(*orig) : qs(orig->body);
        q->set_text(sd(text.left(300)));
        q->set_link(sd(LinkPreviews::firstUrl(qs(orig->body))));
        if (!orig->deleted && !orig->attachments.empty()) {
            // its first file, once it is here (fetchPictures)
            const sc::Attachment &a = orig->attachments.front();
            const QString path = d->filePath(orig->id, a), mime = attachmentMime(a, path);
            const QString shown = needsDisplayCopy(mime) ? displayCopyPath(path) : path;
            const bool here = QFileInfo::exists(shown);
            if (mime.startsWith("video/"_L1)) {
                q->set_video(true);
                if (here)
                    q->set_video_path(sd(shown));
            } else if (here && (shownAsPicture(mime) || needsDisplayCopy(mime))) {
                q->set_thumbnail_path(sd(shown));
            }
        }
    } else {
        q->set_text(sd(tr("The original message is not here")));
    }
}

// one file of a message in a row of its own: the arm its kind takes, and
// whether it is here, coming or gone
void SessionClient::fillAttachment(const sc::Message &m, size_t index, v2::MessageRow *row) const
{
    const sc::Attachment &a = m.attachments[index];
    const QString path = d->filePath(m.id, a);
    const QString mime = attachmentMime(a, path);
    // what a file that is not a picture to libsession turned out to be
    if (!m.gallery_viewable && !a.voice_message)
        qCDebug(lcSession) << "attachment" << m.id << index << "type" << (a.content_type ? qs(*a.content_type) : u"(none)"_s)
                           << "name" << (a.filename ? qs(*a.filename) : u"(none)"_s)
                           << "availability" << int(a.availability) << "file" << QFileInfo::exists(path)
                           << "is" << mime << "picture" << shownAsPicture(mime) << "copy" << needsDisplayCopy(mime);
    // a HEIC the bubble shows through its JPEG copy: a picture still being
    // made reads as one still coming
    const bool copied = needsDisplayCopy(mime);
    const QString shown = copied ? displayCopyPath(path) : path;
    const QString shownMime = copied ? u"image/jpeg"_s : mime;
    v2::Media *media = mediaArm(a, shownMime, row);
    media->set_mime(sd(shownMime));
    if (a.width)
        media->set_width(*a.width);
    if (a.height)
        media->set_height(*a.height);
    if ((copied || shownAsPicture(mime)) && (!a.width || !a.height) && QFileInfo::exists(shown)) {
        // (once a file: the row is made again with every change to it)
        static QHash<QString, QSize> sizes;
        QSize &size = sizes[shown];
        if (!size.isValid())
            size = QImageReader(shown).size();
        media->set_width(size.width());
        media->set_height(size.height());
    }
    if (a.size)
        media->set_size_bytes(quint64(std::max<int64_t>(0, *a.size)));
    if (QFileInfo::exists(shown))
        media->set_path(sd(shown));
    else if (d->fetching.contains(QString::number(m.id) + u'/' + QString::number(index)) || (copied && QFileInfo::exists(path)))
        media->set_downloading(true);
    else if (a.availability == sc::AttachmentAvailability::not_found)
        media->set_download_error(sd(tr("The file is no longer on the server")));
    else if (a.availability == sc::AttachmentAvailability::unreadable)
        media->set_download_error(sd(tr("The file cannot be read")));
}

bool SessionClient::isAlbum(const sc::Message &m) const
{
    if (m.attachments.size() < 2)
        return false;
    for (const sc::Attachment &a : m.attachments) {
        const QString mime = attachmentMime(a, d->filePath(m.id, a));
        // a file not fetched yet whose type nobody gave (iOS: no name, often
        // no type) may well be a photo: fetched as one, and the message is
        // looked at again once it is here
        const bool unknown = mime.isEmpty() || mime == "application/octet-stream"_L1;
        if (a.voice_message
            || !(unknown || shownAsPicture(mime) || needsDisplayCopy(mime) || mime.startsWith("video/"_L1)))
            return false;
    }
    return true;
}

void SessionClient::fillMedia(const sc::Message &m, v2::MessageRow *row) const
{
    // several photos and videos: one album, an item per file, each with an id
    // of its own ("<message>#<index>": what downloading one of them names)
    if (isAlbum(m)) {
        auto *album = row->mutable_album();
        album->set_expected(uint(m.attachments.size()));
        for (size_t i = 0; i < m.attachments.size(); ++i) {
            auto *item = album->add_items();
            item->set_id(std::string(row->id()) + '#' + std::to_string(i));
            item->set_chat_id(row->chat_id());
            *item->mutable_sender() = row->sender();
            item->set_from_me(row->from_me());
            item->set_t_ms(row->t_ms());
            item->set_status(row->status());
            fillAttachment(m, i, item);
        }
        row->set_fallback(sd(attachmentLabel(m)));
        return;
    }

    // otherwise the first file in the message's own bubble; the rest are
    // named below it
    fillAttachment(m, 0, row);
    if (m.attachments.size() > 1) {
        QStringList names;
        for (size_t i = 1; i < m.attachments.size(); ++i)
            names << (m.attachments[i].filename ? qs(*m.attachments[i].filename) : tr("File"));
        const QString body = qs(m.body);
        row->set_text(sd((body.isEmpty() ? QString() : body + u"\n\n"_s)
                         + tr("Also attached (open Session to see them): %1").arg(names.join(u", "_s))));
    }
    row->set_fallback(sd(attachmentLabel(m)));
}
