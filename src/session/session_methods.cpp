// The methods QML calls (Messenger.call): one member each, found by name in
// a table. runMethod checks what all of them need (an open account) and
// turns what libsession throws into the caller's error.
#include "session_p.h"

#include <QFileInfo>
#include <QMimeDatabase>

using namespace Qt::StringLiterals;
using namespace sess;

const QHash<QString, SessionClient::Method> &SessionClient::methods()
{
    static const QHash<QString, Method> table{
        {u"send_text"_s,          &SessionClient::sendText},
        {u"send_media"_s,         &SessionClient::sendMedia},
        {u"send_album"_s,         &SessionClient::sendAlbum},
        {u"chat_mark_read"_s,     &SessionClient::markRead},
        {u"chat_mark_unread"_s,   &SessionClient::markUnread},
        {u"chat_pin"_s,           &SessionClient::pinChat},
        {u"chat_archive"_s,       &SessionClient::archiveChat},
        {u"chat_mute"_s,          &SessionClient::muteChat},
        {u"chat_block"_s,         &SessionClient::blockChat},
        {u"message_delete"_s,     &SessionClient::deleteMessage},
        {u"message_revoke"_s,     &SessionClient::revokeMessage},
        {u"message_react"_s,      &SessionClient::reactMessage},
        {u"send_cancel"_s,        &SessionClient::cancelSend},
        {u"send_retry"_s,         &SessionClient::retrySend},
        {u"media_download"_s,     &SessionClient::downloadMedia},
        {u"message_forward"_s,    &SessionClient::forwardMessage},
        {u"start_chat"_s,         &SessionClient::startChat},
        {u"search_chats"_s,       &SessionClient::searchChats},
        // nothing of the sort in Session's client (yet)
        {u"chat_typing"_s,        &SessionClient::nothingToDo},
        {u"session_update"_s,     &SessionClient::nothingToDo},
        {u"message_mark_played"_s, &SessionClient::nothingToDo},
        {u"chat_request_older"_s, &SessionClient::nothingToDo},
    };
    return table;
}

void SessionClient::runMethod(const QString &method, const QVariantMap &params, Reply reply)
{
    auto fail = [&reply](const QString &message, const QString &code) {
        if (reply)
            reply({}, errorMap(message, code));
    };
    const Method handler = methods().value(method);
    if (!handler) {
        qCInfo(lcSession) << "no such method:" << method;
        return fail(tr("Session can't do this yet"), u"ERROR_CODE_UNKNOWN_METHOD"_s);
    }
    if (!d->client || !m_ready)
        return fail(tr("Not logged in to Session"), u"ERROR_CODE_UNAVAILABLE"_s);
    try {
        (this->*handler)(params, reply);
    } catch (const std::exception &e) {
        // libsession checks its arguments on our thread: a bad id, a message
        // of another chat, ...
        fail(QString::fromUtf8(e.what()), u"ERROR_CODE_INTERNAL"_s);
    }
}

namespace {

// the conversation a method's chat_id or message_id points at, or none
QString paramConvo(const QVariantMap &params)
{
    const QString chatId = params.value(u"chat_id"_s).toString();
    return convoOf(!chatId.isEmpty() ? chatId : params.value(u"message_id"_s).toString());
}

void noSuchChat(const SessionClient::Reply &reply)
{
    if (reply)
        reply({}, errorMap(SessionClient::tr("No such chat"), u"ERROR_CODE_NOT_FOUND"_s));
}

// libsession's message id answered as the app's
auto sentAs(const QString &convo, const SessionClient::Reply &reply)
{
    return [reply, convo](session::Expected<int64_t> id) {
        if (!reply)
            return;
        if (id)
            reply({{u"message_id"_s, messageKey(convo, *id)}}, {});
        else
            reply({}, errorMap(errorText(id.error())));
    };
}

} // namespace

// ---------------------------------------------------------------- sending

void SessionClient::sendText(const QVariantMap &params, const Reply &reply)
{
    const QString convo = paramConvo(params);
    sc::OutgoingMessage out;
    out.body = sd(params.value(u"text"_s).toString());
    if (const qint64 to = messageOf(params.value(u"reply_to"_s).toString()); to >= 0)
        out.reply_to = to;
    d->client->send_message(sc::ConversationId::parse(sd(convo)), std::move(out), sentAs(convo, reply));
}

void SessionClient::sendMedia(const QVariantMap &params, const Reply &reply)
{
    const QString convo = paramConvo(params);
    const QString path = params.value(u"path"_s).toString();
    sc::OutgoingAttachment a;
    a.path = std::filesystem::path(sd(path));
    a.content_type = sd(QMimeDatabase().mimeTypeForFile(path).name());
    a.filename = sd(QFileInfo(path).fileName());
    a.voice_message = params.value(u"voice"_s).toBool() || params.value(u"kind"_s).toString() == "voice_note"_L1;
    if (const int w = params.value(u"width"_s).toInt(); w > 0)
        a.width = uint32_t(w);
    if (const int h = params.value(u"height"_s).toInt(); h > 0)
        a.height = uint32_t(h);
    sc::OutgoingMessage out;
    out.body = sd(params.value(u"caption"_s).toString());
    out.attachments.push_back(std::move(a));
    if (const qint64 to = messageOf(params.value(u"reply_to"_s).toString()); to >= 0)
        out.reply_to = to;
    d->client->send_message(sc::ConversationId::parse(sd(convo)), std::move(out), sentAs(convo, reply));
}

// one message with all the files: Session's album
void SessionClient::sendAlbum(const QVariantMap &params, const Reply &reply)
{
    const QString convo = paramConvo(params);
    sc::OutgoingMessage out;
    out.body = sd(params.value(u"caption"_s).toString());
    for (const QVariant &v : params.value(u"files"_s).toList()) {
        const QString path = v.toMap().value(u"path"_s).toString();
        sc::OutgoingAttachment a;
        a.path = std::filesystem::path(sd(path));
        a.content_type = sd(QMimeDatabase().mimeTypeForFile(path).name());
        a.filename = sd(QFileInfo(path).fileName());
        out.attachments.push_back(std::move(a));
    }
    if (const qint64 to = messageOf(params.value(u"reply_to"_s).toString()); to >= 0)
        out.reply_to = to;
    d->client->send_message(sc::ConversationId::parse(sd(convo)), std::move(out), sentAs(convo, reply));
}

void SessionClient::forwardMessage(const QVariantMap &params, const Reply &reply)
{
    // a copy of its text and files (those fetched), sent to each chat
    const qint64 id = messageOf(params.value(u"message_id"_s).toString());
    const QStringList to = params.value(u"to_chat_ids"_s).toStringList();
    d->client->message(id, [this, to, reply](session::Expected<std::optional<sc::Message>> m) {
        if (!m || !*m) {
            if (reply)
                reply({}, errorMap(tr("No such message"), u"ERROR_CODE_NOT_FOUND"_s));
            return;
        }
        for (const QString &chat : to) {
            sc::OutgoingMessage out;
            out.body = (*m)->body;
            for (const sc::Attachment &a : (*m)->attachments) {
                const QString path = d->filePath((*m)->id, a);
                if (!QFileInfo::exists(path))
                    continue;
                sc::OutgoingAttachment oa;
                oa.path = std::filesystem::path(sd(path));
                oa.content_type = a.content_type;
                oa.filename = a.filename;
                oa.width = a.width;
                oa.height = a.height;
                out.attachments.push_back(std::move(oa));
            }
            if (out.body.empty() && out.attachments.empty())
                continue;
            d->client->send_message(sc::ConversationId::parse(sd(convoOf(chat))), std::move(out),
                                    [](session::Expected<int64_t>) {});
        }
        if (reply)
            reply({}, {});
    });
}

void SessionClient::cancelSend(const QVariantMap &params, const Reply &reply)
{
    // a message that never left goes as any other of ours here
    d->client->delete_message(messageOf(params.value(u"message_id"_s).toString()), answerBool(reply));
}

void SessionClient::retrySend(const QVariantMap &params, const Reply &reply)
{
    // the first failure is the answer, or the last one's success
    const QStringList ids = retryIds(params);
    auto left = std::make_shared<qsizetype>(ids.size());
    const Reply one = [reply, left](const QVariantMap &r, const QVariantMap &error) {
        if (*left <= 0)
            return;
        *left = error.isEmpty() ? *left - 1 : 0;
        if (*left == 0 && reply)
            reply(r, error);
    };
    for (const QString &id : ids)
        d->client->retry_send(messageOf(id), nullptr, answerBool(one));
}

// ---------------------------------------------------------------- chats

void SessionClient::markRead(const QVariantMap &params, const Reply &reply)
{
    sc::AnyConversation *c = d->convo(paramConvo(params));
    if (!c)
        return noSuchChat(reply);
    c->mark_read(answer(reply));
}

void SessionClient::markUnread(const QVariantMap &params, const Reply &reply)
{
    sc::AnyConversation *c = d->convo(paramConvo(params));
    if (!c)
        return noSuchChat(reply);
    c->set_marked_unread(params.value(u"unread"_s, true).toBool(), answer(reply));
}

void SessionClient::pinChat(const QVariantMap &params, const Reply &reply)
{
    sc::AnyConversation *c = d->convo(paramConvo(params));
    if (!c)
        return noSuchChat(reply);
    c->set_priority(params.value(u"pinned"_s).toBool() ? 1 : 0, answer(reply));
}

void SessionClient::archiveChat(const QVariantMap &params, const Reply &reply)
{
    // hidden from the list, as Session hides a conversation
    sc::AnyConversation *c = d->convo(paramConvo(params));
    if (!c)
        return noSuchChat(reply);
    c->set_priority(params.value(u"archived"_s).toBool() ? -1 : 0, answer(reply));
}

void SessionClient::muteChat(const QVariantMap &params, const Reply &reply)
{
    using namespace std::chrono;
    sc::AnyConversation *c = d->convo(paramConvo(params));
    if (!c)
        return noSuchChat(reply);
    const bool muted = params.value(u"muted"_s).toBool();
    const qint64 ms = params.value(u"duration_ms"_s).toLongLong();
    if (!muted) {
        c->set_mute_until(sys_seconds{}, answer(reply));
        c->set_notifications(session::config::notify_mode::defaulted, [](session::Expected<void>) {});
    } else if (ms > 0) {
        c->set_mute_until(time_point_cast<seconds>(system_clock::now() + milliseconds(ms)), answer(reply));
    } else {
        c->set_notifications(session::config::notify_mode::disabled, answer(reply));
    }
}

void SessionClient::blockChat(const QVariantMap &params, const Reply &reply)
{
    sc::AnyConversation *c = d->convo(paramConvo(params));
    if (!c || !c->dm())
        return noSuchChat(reply);
    c->dm()->set_blocked(params.value(u"blocked"_s).toBool(), answer(reply));
}

void SessionClient::startChat(const QVariantMap &params, const Reply &reply)
{
    const QString target = params.value(u"session_id"_s).toString().trimmed().toLower();
    if (!isSessionId(target)) {
        if (reply)
            reply({}, errorMap(tr("A Session ID is 66 characters, starting with 05"), u"ERROR_CODE_INVALID"_s));
        return;
    }
    const QByteArray raw = QByteArray::fromHex(target.toLatin1());
    const auto *bytes = reinterpret_cast<const std::byte *>(raw.constData());
    d->client->open_dm(sc::ConversationId::dm(std::span<const std::byte, 33>(bytes, 33)),
                       [this, reply](session::Expected<std::optional<sc::DM>> dm) {
        if (!dm || !*dm) {
            if (reply)
                reply({}, errorMap(dm ? tr("Could not start the chat") : errorText(dm.error())));
            return;
        }
        const QString id = qs((*dm)->id.to_string());
        d->convos.insert_or_assign(id, sc::AnyConversation(std::move(**dm)));
        chatsChanged();
        if (reply)
            reply({{u"chat_id"_s, chatKey(id)}}, {});
        Q_EMIT chatStarted(chatKey(id));
    });
}

void SessionClient::searchChats(const QVariantMap &params, const Reply &reply)
{
    const QString q = params.value(u"query"_s).toString().trimmed();
    QVariantList out;
    for (const auto &[id, c] : d->convos) {
        const QString name = c.display_name().empty() ? id : qs(c.display_name());
        if (name.contains(q, Qt::CaseInsensitive) || id.startsWith(q, Qt::CaseInsensitive))
            out << QVariantMap{{u"chat_id"_s, chatKey(id)}, {u"name"_s, name}};
    }
    if (reply)
        reply({{u"chats"_s, out}}, {});
}

// ---------------------------------------------------------------- messages

void SessionClient::deleteMessage(const QVariantMap &params, const Reply &reply)
{
    const qint64 id = messageOf(params.value(u"message_id"_s).toString());
    if (params.value(u"for_everyone"_s).toBool())
        d->client->delete_message_everywhere(id, answerBool(reply));
    else
        d->client->delete_message(id, answerBool(reply));
}

void SessionClient::revokeMessage(const QVariantMap &params, const Reply &reply)
{
    d->client->delete_message_everywhere(messageOf(params.value(u"message_id"_s).toString()), answerBool(reply));
}

// An emoji (the one clicked, "toggle", else "emoji"): ours with it taken
// back if we had it, added if not (Session keeps every emoji of a reactor, as
// its own apps do, rather than one each). No emoji: all of ours taken back.
void SessionClient::reactMessage(const QVariantMap &params, const Reply &reply)
{
    const qint64 id = messageOf(params.value(u"message_id"_s).toString());
    QString picked = params.value(u"toggle"_s).toString();
    if (picked.isEmpty())
        picked = params.value(u"emoji"_s).toString();
    const std::string emoji = picked.toStdString();
    d->client->message(id, [this, id, emoji, reply](session::Expected<std::optional<sc::Message>> m) {
        if (!m || !*m) {
            if (reply)
                reply({}, errorMap(tr("No such message"), u"ERROR_CODE_NOT_FOUND"_s));
            return;
        }
        std::vector<std::string> ours;
        bool had = false;
        for (const sc::Reaction &r : (*m)->reactions) {
            if (!r.ours)
                continue;
            ours.push_back(r.emoji);
            had = had || r.emoji == emoji;
        }
        if (!emoji.empty()) {
            if (had)
                d->client->unreact(id, emoji, answerBool(reply));
            else
                d->client->react(id, emoji, answerBool(reply));
            return;
        }
        for (const std::string &e : ours)
            d->client->unreact(id, e, nullptr);
        if (reply)
            reply({}, {});
    });
}

void SessionClient::downloadMedia(const QVariantMap &params, const Reply &reply)
{
    const QString id = params.value(u"message_id"_s).toString();
    fetchFile(messageOf(id), params.contains(u"index"_s) ? params.value(u"index"_s).toInt() : attachmentOf(id), reply);
}

void SessionClient::nothingToDo(const QVariantMap &, const Reply &reply)
{
    if (reply)
        reply({}, {});
}
