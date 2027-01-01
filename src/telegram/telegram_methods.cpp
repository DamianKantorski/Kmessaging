#include "telegram_p.h"

double TelegramClient::call(const QString &method, const QVariantMap &params, const QJSValue &callback)
{
    QPointer<TelegramClient> self(this);
    QJSValue cb = callback;
    runMethod(method, params, [self, cb](const QVariantMap &result, const QVariantMap &error) mutable {
        if (!self)
            return;
        QJSEngine *e = self->m_engine;
        if (!error.isEmpty())
            qCWarning(lcTg) << "method failed:" << error.value(u"message"_s).toString();
        if (!cb.isCallable() || !e)
            return;
        cb.call({error.isEmpty() ? e->toScriptValue(result) : QJSValue(QJSValue::NullValue),
                 error.isEmpty() ? QJSValue(QJSValue::NullValue) : e->toScriptValue(error)});
    });
    return 0;
}

void TelegramClient::call(const QString &method, const QVariantMap &params, Reply reply)
{
    runMethod(method, params, std::move(reply));
}

QJsonValue TelegramClient::replyTo(const QString &id) const
{
    qint64 c = 0, m = 0;
    if (!parseMessageId(id, &c, &m))
        return QJsonValue();
    return QJsonValue(QJsonObject{{"@type"_L1, u"inputMessageReplyToMessage"_s}, {"message_id"_L1, m}});
}

// What the user typed as Telegram's formatted text. Telegram's own markup
// (**bold**, __italic__, ~~strike~~, ||spoiler||, `code`, ```pre```,
// [text](url)) through TDLib's parseMarkdown, and WhatsApp's (*bold*,
// _italic_, ~strike~) too, as it is written in both services here; code
// spans are left as they are.
static QJsonObject formatted(const QString &text)
{
    static const QRegularExpression code(u"```[\\s\\S]*?```|`[^`\\n]*`"_s);
    static const QRegularExpression bold(u"(^|[\\s(])\\*([^*\\n]+)\\*(?=$|[\\s.,!?:;)])"_s);
    static const QRegularExpression italic(u"(^|[\\s(])_([^_\\n]+)_(?=$|[\\s.,!?:;)])"_s);
    static const QRegularExpression strike(u"(^|[\\s(])~([^~\\n]+)~(?=$|[\\s.,!?:;)])"_s);
    auto whatsapp = [](QString t) {
        t.replace(bold, u"\\1**\\2**"_s);
        t.replace(italic, u"\\1__\\2__"_s);
        t.replace(strike, u"\\1~~\\2~~"_s);
        return t;
    };
    QString md;
    qsizetype at = 0;
    for (auto it = code.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        md += whatsapp(text.mid(at, m.capturedStart() - at)) + m.captured();
        at = m.capturedEnd();
    }
    md += whatsapp(text.mid(at));

    const QJsonObject plain{{"@type"_L1, u"formattedText"_s}, {"text"_L1, text}};
    const QJsonObject req{{"@type"_L1, u"parseMarkdown"_s},
                          {"text"_L1, QJsonObject{{"@type"_L1, u"formattedText"_s}, {"text"_L1, md}}}};
    // td_execute: synchronous, any thread, no client needed
    const char *r = td_execute(QJsonDocument(req).toJson(QJsonDocument::Compact).constData());
    const QJsonObject parsed = r ? QJsonDocument::fromJson(QByteArray(r)).object() : QJsonObject();
    return type(parsed) == "formattedText"_L1 ? parsed : plain;
}

QJsonObject TelegramClient::mediaContent(const QVariantMap &params) const
{
    const QString path = params.value(u"path"_s).toString();
    const QString mime = path.isEmpty() ? QString() : QMimeDatabase().mimeTypeForFile(path).name();
    // a file Telegram already has (a sticker or GIF from the library) goes
    // by its id; one of ours is uploaded
    const int fileId = params.value(u"file_id"_s).toInt();
    const QJsonObject inputFile = fileId ? QJsonObject{{"@type"_L1, u"inputFileId"_s}, {"id"_L1, fileId}}
                                         : QJsonObject{{"@type"_L1, u"inputFileLocal"_s}, {"path"_L1, path}};
    const QJsonObject caption = formatted(params.value(u"caption"_s).toString());

    // field: photo, video, document, animation, audio, sticker, voice_note;
    // cls its class name part. Newer TDLib wraps the file in inputPhoto &
    // co., older takes it in the message itself
    auto content = [&](const QString &field, const QString &cls, QJsonObject extra = {}, bool withCaption = true) {
        QJsonObject c{{"@type"_L1, u"inputMessage"_s + cls}};
        if (withCaption)
            c.insert("caption"_L1, caption);
        if (m_flatMedia) {
            c.insert(field, inputFile);
            for (auto it = extra.begin(); it != extra.end(); ++it)
                c.insert(it.key(), it.value());
        } else {
            extra.insert("@type"_L1, u"input"_s + cls);
            extra.insert(field, inputFile);
            c.insert(field, extra);
        }
        return c;
    };
    const QString kind = params.value(u"kind"_s).toString();
    const QJsonObject size{{"width"_L1, params.value(u"width"_s).toInt()}, {"height"_L1, params.value(u"height"_s).toInt()}};
    QJsonObject c;
    if (kind == "sticker"_L1) {
        c = content(u"sticker"_s, u"Sticker"_s, size, false);
        // beside the sticker in both forms
        c.insert("emoji"_L1, params.value(u"emoji"_s).toString());
    } else if (kind == "voice_note"_L1) {
        // waveform: TDLib's bytes, as base64
        c = content(u"voice_note"_s, u"VoiceNote"_s,
                    {{"duration"_L1, params.value(u"duration"_s).toInt()},
                     {"waveform"_L1, params.value(u"waveform"_s).toString()}});
    } else if (kind == "animation"_L1) {
        QJsonObject extra = size;
        extra.insert("duration"_L1, params.value(u"duration"_s).toInt());
        c = content(u"animation"_s, u"Animation"_s, extra);
    } else if (params.value(u"as_document"_s).toBool())
        c = content(u"document"_s, u"Document"_s);
    else if (mime == "image/gif"_L1)
        c = content(u"animation"_s, u"Animation"_s);
    else if (mime.startsWith("image/"_L1))
        c = content(u"photo"_s, u"Photo"_s);
    else if (mime.startsWith("video/"_L1))
        c = content(u"video"_s, u"Video"_s, {{"supports_streaming"_L1, true}});
    else if (mime.startsWith("audio/"_L1))
        c = content(u"audio"_s, u"Audio"_s);
    else
        c = content(u"document"_s, u"Document"_s);
    return c;
}

void TelegramClient::sendMedia(qint64 chat, const QVariantMap &params, Reply reply)
{
    const QJsonObject c = mediaContent(params);
    QJsonObject req{{"@type"_L1, u"sendMessage"_s}, {"chat_id"_L1, chat}, {"input_message_content"_L1, c}};
    const QJsonValue rt = replyTo(params.value(u"reply_to"_s).toString());
    if (!rt.isNull())
        req.insert("reply_to"_L1, rt);
    // the answer waits for the upload: the file must stay until then
    send(req, [this, chat, params, reply](const QJsonObject &r) {
        if (type(r) == "error"_L1) {
            if (!m_flatMedia && str(r, "message"_L1).contains("Unknown class"_L1)) {
                m_flatMedia = true;
                sendMedia(chat, params, reply);
                return;
            }
            reply({}, errorMap(r));
            return;
        }
        m_sending.insert({num(r, "chat_id"_L1), num(r, "id"_L1)}, reply);
    });
}

// several photos and videos as one album (two to ten)
void TelegramClient::sendAlbum(qint64 chat, const QVariantMap &params, Reply reply)
{
    QJsonArray contents;
    for (const QVariant &v : params.value(u"files"_s).toList()) {
        QVariantMap file = v.toMap();
        if (contents.isEmpty())
            file.insert(u"caption"_s, params.value(u"caption"_s));
        contents.append(mediaContent(file));
    }
    QJsonObject req{{"@type"_L1, u"sendMessageAlbum"_s}, {"chat_id"_L1, chat}, {"input_message_contents"_L1, contents}};
    const QJsonValue rt = replyTo(params.value(u"reply_to"_s).toString());
    if (!rt.isNull())
        req.insert("reply_to"_L1, rt);
    send(req, [this, chat, params, reply](const QJsonObject &r) {
        if (type(r) == "error"_L1) {
            if (!m_flatMedia && str(r, "message"_L1).contains("Unknown class"_L1)) {
                m_flatMedia = true;
                sendAlbum(chat, params, reply);
                return;
            }
            reply({}, errorMap(r));
            return;
        }
        // answered once every file has gone up or failed: until then they
        // must stay; the first error is the answer
        const QJsonArray sent = r.value("messages"_L1).toArray();
        struct State {
            qsizetype left = 0;
            QVariantMap error;
        };
        auto state = std::make_shared<State>();
        for (const QJsonValue &v : sent)
            state->left += v.isObject();
        if (state->left < sent.size())
            state->error = errorMap(tr("Telegram did not take all of the files"));
        if (state->left == 0) {
            reply({}, state->error);
            return;
        }
        for (const QJsonValue &v : sent) {
            if (!v.isObject())
                continue;
            const QJsonObject m = v.toObject();
            m_sending.insert({num(m, "chat_id"_L1), num(m, "id"_L1)}, [state, reply](const QVariantMap &, const QVariantMap &error) {
                if (state->error.isEmpty())
                    state->error = error;
                if (--state->left == 0)
                    reply({}, state->error);
            });
        }
    });
}

qint64 TelegramClient::parseChatId(const QString &id)
{
    if (!id.startsWith("tg:"_L1))
        return 0;
    return id.mid(3).section(u'/', 0, 0).toLongLong();
}

bool TelegramClient::parseMessageId(const QString &id, qint64 *chat, qint64 *msg) const
{
    if (!id.startsWith("tg:"_L1) || !id.contains(u'/'))
        return false;
    *chat = id.mid(3).section(u'/', 0, 0).toLongLong();
    *msg = id.section(u'/', 1, 1).toLongLong();
    return *chat != 0 && *msg != 0;
}

// What QML (and the notification reply) asks of Telegram, by name: one
// handler each, picked from a table
void TelegramClient::runMethod(const QString &method, const QVariantMap &params, Reply reply)
{
    if (!reply)
        reply = [](const QVariantMap &, const QVariantMap &) {};
    if (!isConnected()) {
        reply({}, errorMap(tr("Telegram is not connected")));
        return;
    }
    static const QHash<QString, void (TelegramClient::*)(const Call &)> handlers{
        {u"send_text"_s, &TelegramClient::callSendText},
        {u"send_media"_s, &TelegramClient::callSendMedia},
        {u"send_album"_s, &TelegramClient::callSendAlbum},
        {u"sticker_sets"_s, &TelegramClient::callStickerSets},
        {u"message_forward"_s, &TelegramClient::callMessageForward},
        {u"search_messages"_s, &TelegramClient::callSearchMessages},
        {u"stickers"_s, &TelegramClient::callStickers},
        {u"animations"_s, &TelegramClient::callAnimations},
        {u"chat_mark_read"_s, &TelegramClient::callChatMarkRead},
        {u"chat_typing"_s, &TelegramClient::callChatTyping},
        {u"media_download"_s, &TelegramClient::callMediaDownload},
        {u"media_stream"_s, &TelegramClient::callMediaDownload},
        {u"message_react"_s, &TelegramClient::callMessageReact},
        {u"message_edit"_s, &TelegramClient::callMessageEdit},
        {u"send_cancel"_s, &TelegramClient::callSendCancel},
        {u"send_retry"_s, &TelegramClient::callSendRetry},
        {u"message_revoke"_s, &TelegramClient::callMessageRevoke},
        {u"message_delete"_s, &TelegramClient::callMessageRevoke},
        {u"emoji_click"_s, &TelegramClient::callEmojiClick},
        {u"message_mark_played"_s, &TelegramClient::callMessageMarkPlayed},
        {u"chat_pin"_s, &TelegramClient::callChatPin},
        {u"chat_mute"_s, &TelegramClient::callChatMute},
        {u"chat_archive"_s, &TelegramClient::callChatArchive},
        {u"chat_block"_s, &TelegramClient::callChatBlock},
        {u"contacts_search"_s, &TelegramClient::callContactsSearch},
        {u"chat_ensure_direct"_s, &TelegramClient::callChatEnsureDirect},
        {u"search_chats"_s, &TelegramClient::callSearchChats},
        {u"session_update"_s, &TelegramClient::callNothing},
        {u"chat_request_older"_s, &TelegramClient::callNothing},
        {u"daemon_reconnect"_s, &TelegramClient::callNothing},
    };
    const auto handler = handlers.value(method);
    if (!handler) {
        reply({}, errorMap(tr("Not available for Telegram yet: %1").arg(method)));
        return;
    }
    Call c;
    c.method = method;
    c.params = params;
    c.chat = parseChatId(params.value(u"chat_id"_s).toString());
    parseMessageId(params.value(u"message_id"_s).toString(), &c.mchat, &c.mid);
    c.reply = reply;
    // the plain answer of TDLib's {"@type":"ok"} or an error
    c.done = [reply](const QJsonObject &r) {
        if (type(r) == "error"_L1)
            reply({}, errorMap(r));
        else
            reply({}, {});
    };
    (this->*handler)(c);
}

void TelegramClient::callSendText(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    QJsonObject req{{"@type"_L1, u"sendMessage"_s}, {"chat_id"_L1, chat},
                    {"input_message_content"_L1,
                     QJsonObject{{"@type"_L1, u"inputMessageText"_s},
                                 {"text"_L1, formatted(params.value(u"text"_s).toString())}}}};
    const QJsonValue rt = replyTo(params.value(u"reply_to"_s).toString());
    if (!rt.isNull())
        req.insert("reply_to"_L1, rt);
    send(req, [reply](const QJsonObject &r) {
        if (type(r) == "error"_L1)
            reply({}, errorMap(r));
        else
            reply({{u"message_id"_s, messageKey(num(r, "chat_id"_L1), num(r, "id"_L1))}}, {});
    });
}

void TelegramClient::callSendMedia(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    sendMedia(chat, params, reply);
}

void TelegramClient::callSendAlbum(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    sendAlbum(chat, params, reply);
}

void TelegramClient::callChatMarkRead(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    const QJsonObject c = m_chats.value(chat);
    qint64 upTo = mid;
    qint64 dummy = 0;
    if (!upTo)
        parseMessageId(params.value(u"up_to_message_id"_s).toString(), &dummy, &upTo);
    if (!upTo)
        upTo = num(obj(c, "last_message"_L1), "id"_L1);
    if (c.value("is_marked_as_unread"_L1).toBool())
        send(QJsonObject{{"@type"_L1, u"toggleChatIsMarkedAsUnread"_s}, {"chat_id"_L1, chat},
                         {"is_marked_as_unread"_L1, false}});
    if (!upTo) {
        reply({}, {});
        return;
    }
    send(QJsonObject{{"@type"_L1, u"viewMessages"_s}, {"chat_id"_L1, chat},
                     {"message_ids"_L1, QJsonArray{upTo}}, {"force_read"_L1, true}},
         done);
}

void TelegramClient::callChatTyping(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    QString action = u"chatActionCancel"_s;
    if (params.value(u"recording"_s).toBool())
        action = u"chatActionRecordingVoiceNote"_s;
    else if (params.value(u"composing"_s).toBool())
        action = u"chatActionTyping"_s;
    send(QJsonObject{{"@type"_L1, u"sendChatAction"_s}, {"chat_id"_L1, chat},
                     {"action"_L1, QJsonObject{{"@type"_L1, action}}}},
         done);
}

void TelegramClient::callMediaDownload(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    const QJsonObject f = mainFile(obj(findMessage(mchat, mid), "content"_L1));
    if (f.isEmpty()) {
        reply({}, errorMap(tr("This message has no file")));
        return;
    }
    m_fileMessages[f.value("id"_L1).toInt()].insert({mchat, mid});
    send(QJsonObject{{"@type"_L1, u"downloadFile"_s}, {"file_id"_L1, f.value("id"_L1).toInt()},
                     {"priority"_L1, 32}, {"offset"_L1, 0}, {"limit"_L1, 0}, {"synchronous"_L1, false}},
         [reply](const QJsonObject &r) {
             if (type(r) == "error"_L1)
                 reply({}, errorMap(r));
             else
                 reply({}, {});
         });
}

void TelegramClient::callMessageReact(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    const QString emoji = params.value(u"emoji"_s).toString();
    if (emoji.isEmpty()) {
        // take back mine
        const QJsonArray rs = obj(obj(findMessage(mchat, mid), "interaction_info"_L1), "reactions"_L1)
                                  .value("reactions"_L1).toArray();
        bool any = false;
        for (const QJsonValue &v : rs) {
            const QJsonObject r = v.toObject();
            if (!r.value("is_chosen"_L1).toBool())
                continue;
            any = true;
            send(QJsonObject{{"@type"_L1, u"removeMessageReaction"_s}, {"chat_id"_L1, mchat},
                             {"message_id"_L1, mid}, {"reaction_type"_L1, obj(r, "type"_L1)}});
        }
        Q_UNUSED(any)
        reply({}, {});
        return;
    }
    send(QJsonObject{{"@type"_L1, u"addMessageReaction"_s}, {"chat_id"_L1, mchat}, {"message_id"_L1, mid},
                     {"reaction_type"_L1, QJsonObject{{"@type"_L1, u"reactionTypeEmoji"_s}, {"emoji"_L1, emoji}}},
                     {"is_big"_L1, false}, {"update_recent_reactions"_L1, true}},
         done);
}

void TelegramClient::callMessageEdit(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    send(QJsonObject{{"@type"_L1, u"editMessageText"_s}, {"chat_id"_L1, mchat}, {"message_id"_L1, mid},
                     {"input_message_content"_L1,
                      QJsonObject{{"@type"_L1, u"inputMessageText"_s},
                                  {"text"_L1, formatted(params.value(u"text"_s).toString())}}}},
         done);
}

void TelegramClient::callSendCancel(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    // deleting a message still being sent stops the send (and its upload)
    QJsonObject m;
    for (const Sub &s : std::as_const(m_subs))
        if (s.kind == "messages"_L1 && s.chatId == mchat && s.messages.contains(mid))
            m = s.messages.value(mid);
    if (!m.isEmpty() && !m.contains("sending_state"_L1)) {
        reply({}, {{u"code"_s, u"ERROR_CODE_REJECTED"_s}, {u"message"_s, tr("The message has already gone out")}});
        return;
    }
    send(QJsonObject{{"@type"_L1, u"deleteMessages"_s}, {"chat_id"_L1, mchat},
                     {"message_ids"_L1, QJsonArray{mid}}, {"revoke"_L1, false}},
         done);
}

void TelegramClient::callSendRetry(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    // TDLib wants them in the chat's order; each goes away and comes back as
    // a new message at the end
    QList<qint64> ids;
    for (const QString &key : retryIds(params)) {
        qint64 c = 0, m = 0;
        if (parseMessageId(key, &c, &m) && c == mchat)
            ids << m;
    }
    std::sort(ids.begin(), ids.end());
    QJsonArray list;
    for (qint64 m : std::as_const(ids))
        list.append(m);
    send(QJsonObject{{"@type"_L1, u"resendMessages"_s}, {"chat_id"_L1, mchat}, {"message_ids"_L1, list}},
         [reply](const QJsonObject &r) {
             if (type(r) == "error"_L1) {
                 reply({}, errorMap(r));
                 return;
             }
             // null in the place of one that can't be sent again
             for (const QJsonValue &v : r.value("messages"_L1).toArray())
                 if (!v.isObject()) {
                     reply({}, errorMap(tr("Telegram does not let this message be sent again")));
                     return;
                 }
             reply({}, {});
         });
}

void TelegramClient::callMessageRevoke(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    send(QJsonObject{{"@type"_L1, u"deleteMessages"_s}, {"chat_id"_L1, mchat},
                     {"message_ids"_L1, QJsonArray{mid}}, {"revoke"_L1, method == "message_revoke"_L1}},
         done);
}

void TelegramClient::callEmojiClick(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    // TDLib tells the other side; the answer is the effect to play over
    // the chat, or a 404 when the emoji itself should just play again
    const QString key = messageKey(mchat, mid);
    send(QJsonObject{{"@type"_L1, u"clickAnimatedEmojiMessage"_s}, {"chat_id"_L1, mchat}, {"message_id"_L1, mid}},
         [this, reply, key](const QJsonObject &r) {
             const bool effect = type(r) == "sticker"_L1;
             if (effect)
                 playEffect(key, r);
             reply({{u"effect"_s, effect}}, {});
         });
}

void TelegramClient::callMessageMarkPlayed(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    send(QJsonObject{{"@type"_L1, u"openMessageContent"_s}, {"chat_id"_L1, mchat}, {"message_id"_L1, mid}}, done);
}

void TelegramClient::callChatPin(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    send(QJsonObject{{"@type"_L1, u"toggleChatIsPinned"_s}, {"chat_list"_L1, listObject(u"chatListMain"_s)},
                     {"chat_id"_L1, chat}, {"is_pinned"_L1, params.value(u"pinned"_s).toBool()}},
         done);
}

void TelegramClient::callChatMute(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    QJsonObject ns = obj(m_chats.value(chat), "notification_settings"_L1);
    ns.insert("@type"_L1, u"chatNotificationSettings"_s);
    ns.insert("use_default_mute_for"_L1, false);
    ns.insert("mute_for"_L1, params.value(u"muted"_s).toBool() ? 366 * 24 * 3600 * 10 : 0);
    send(QJsonObject{{"@type"_L1, u"setChatNotificationSettings"_s}, {"chat_id"_L1, chat},
                     {"notification_settings"_L1, ns}},
         done);
}

void TelegramClient::callChatBlock(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    const qint64 person = num(obj(m_chats.value(chat), "type"_L1), "user_id"_L1);
    if (person == 0) {
        reply({}, errorMap(tr("Only a person can be blocked")));
        return;
    }
    QJsonObject req{{"@type"_L1, u"setMessageSenderBlockList"_s},
                    {"sender_id"_L1, QJsonObject{{"@type"_L1, u"messageSenderUser"_s}, {"user_id"_L1, person}}}};
    // (no list: unblocked)
    if (params.value(u"blocked"_s).toBool())
        req.insert("block_list"_L1, QJsonObject{{"@type"_L1, u"blockListMain"_s}});
    send(req, done);
}

void TelegramClient::callChatArchive(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    send(QJsonObject{{"@type"_L1, u"addChatToList"_s}, {"chat_id"_L1, chat},
                     {"chat_list"_L1, listObject(params.value(u"archived"_s).toBool() ? u"chatListArchive"_s
                                                                                     : u"chatListMain"_s)}},
         done);
}

void TelegramClient::callContactsSearch(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    // people to start a chat with: the contacts (all of them for an
    // empty query), plus a public @username and a phone number, if the
    // query looks like one
    const QString q = params.value(u"query"_s).toString().trimmed();
    auto out = std::make_shared<QVariantList>();
    auto seen = std::make_shared<QSet<QString>>();
    auto add = [out, seen](const QVariantMap &m) {
        const QString key = m.value(u"kind"_s).toString() + m.value(u"id"_s).toString();
        if (!seen->contains(key)) {
            seen->insert(key);
            out->append(m);
        }
    };
    static const QRegularExpression userRe(u"^@?([A-Za-z][A-Za-z0-9_]{3,31})$"_s);
    const QRegularExpressionMatch um = userRe.match(q);
    const QString username = um.hasMatch() ? um.captured(1) : QString();
    QString digits = q;
    digits.remove(QRegularExpression(u"[\\s()+-]"_s));
    const QString phone = digits.size() >= 7 && digits.size() <= 15 && digits.toLongLong() > 0 ? digits : QString();

    auto finish = [out, reply] { reply({{u"results"_s, *out}}, {}); };
    auto byPhone = [this, phone, add, finish] {
        if (phone.isEmpty()) {
            finish();
            return;
        }
        send(QJsonObject{{"@type"_L1, u"searchUserByPhoneNumber"_s}, {"phone_number"_L1, phone}, {"only_local"_L1, false}},
             [this, add, finish](const QJsonObject &r) {
                 if (type(r) == "user"_L1) {
                     putUser(r);
                     add(userResult(num(r, "id"_L1)));
                 }
                 finish();
             });
    };
    auto byUsername = [this, username, add, byPhone] {
        if (username.isEmpty()) {
            byPhone();
            return;
        }
        send(QJsonObject{{"@type"_L1, u"searchPublicChat"_s}, {"username"_L1, username}},
             [this, add, byPhone](const QJsonObject &r) {
                 if (type(r) == "chat"_L1) {
                     putChat(r);
                     const QString t = type(obj(r, "type"_L1));
                     if (t == "chatTypePrivate"_L1) {
                         add(userResult(num(obj(r, "type"_L1), "user_id"_L1)));
                     } else {
                         const QJsonArray names = obj(r, "usernames"_L1).value("active_usernames"_L1).toArray();
                         add({{u"kind"_s, u"chat"_s}, {u"id"_s, chatKey(num(r, "id"_L1))},
                              {u"name"_s, str(r, "title"_L1)},
                              {u"detail"_s, names.isEmpty() ? QString() : u'@' + names.first().toString()},
                              {u"avatar_path"_s, avatarOfChat(r)}});
                     }
                 }
                 byPhone();
             });
    };
    QJsonObject contacts = q.isEmpty() ? QJsonObject{{"@type"_L1, u"getContacts"_s}}
                                       : QJsonObject{{"@type"_L1, u"searchContacts"_s}, {"query"_L1, q}, {"limit"_L1, 50}};
    send(contacts, [this, add, byUsername](const QJsonObject &r) {
        if (type(r) == "users"_L1) {
            QList<QVariantMap> people;
            const QJsonArray ids = r.value("user_ids"_L1).toArray();
            for (const QJsonValue &v : ids)
                people << userResult(num(v));
            std::sort(people.begin(), people.end(), [](const QVariantMap &a, const QVariantMap &b) {
                return QString::localeAwareCompare(a.value(u"name"_s).toString(), b.value(u"name"_s).toString()) < 0;
            });
            for (const QVariantMap &m : std::as_const(people))
                add(m);
        }
        byUsername();
    });
}

void TelegramClient::callChatEnsureDirect(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    // the private chat with somebody (made if there is none; nothing
    // is sent until you write)
    const qint64 user = params.value(u"user_id"_s).toString().toLongLong();
    if (!user) {
        reply({}, errorMap(tr("No such person")));
        return;
    }
    send(QJsonObject{{"@type"_L1, u"createPrivateChat"_s}, {"user_id"_L1, user}, {"force"_L1, false}},
         [this, reply](const QJsonObject &r) {
             if (type(r) == "error"_L1) {
                 reply({}, errorMap(r));
                 return;
             }
             putChat(r);
             reply({{u"chat_id"_s, chatKey(num(r, "id"_L1))}}, {});
         });
}

void TelegramClient::callSearchChats(const Call &call)
{
    const auto &[method, params, chat, mchat, mid, reply, done] = call;
    const int limit = std::max(1, params.value(u"limit"_s).toInt());
    send(QJsonObject{{"@type"_L1, u"searchChats"_s}, {"query"_L1, params.value(u"query"_s).toString()},
                     {"limit"_L1, limit}},
         [this, reply](const QJsonObject &r) {
             if (type(r) == "error"_L1) {
                 reply({}, errorMap(r));
                 return;
             }
             QVariantList chats;
             const QJsonArray ids = r.value("chat_ids"_L1).toArray();
             for (const QJsonValue &v : ids) {
                 const QJsonObject c = m_chats.value(num(v));
                 if (c.isEmpty())
                     continue;
                 v2::ChatRow row;
                 fillChat(c, &row);
                 QVariantMap map;
                 // the same shape a View row has
                 map = pb::toVariant(row);
                 chats << map;
             }
             reply({{u"chats"_s, chats}}, {});
         });
}

// what the daemon needs and TDLib does by itself
void TelegramClient::callNothing(const Call &call)
{
    call.reply({}, {});
}

// --- the sticker and GIF picker

// installed sticker sets: {sets: [{id, title, cover}]}
void TelegramClient::callStickerSets(const Call &call)
{
    const Reply reply = call.reply;
    send(QJsonObject{{"@type"_L1, u"getInstalledStickerSets"_s},
                     {"sticker_type"_L1, QJsonObject{{"@type"_L1, u"stickerTypeRegular"_s}}}},
         [this, reply](const QJsonObject &r) {
             if (type(r) == "error"_L1) {
                 reply({}, errorMap(r));
                 return;
             }
             QVariantList sets;
             const QJsonArray arr = r.value("sets"_L1).toArray();
             for (const QJsonValue &v : arr) {
                 const QJsonObject set = v.toObject();
                 const QJsonArray covers = set.value("covers"_L1).toArray();
                 sets << QVariantMap{{u"id"_s, QString::number(num(set, "id"_L1))},
                                     {u"title"_s, str(set, "title"_L1)},
                                     {u"cover"_s, covers.isEmpty() ? QVariantMap() : pickerItem(covers.first().toObject())}};
             }
             reply({{u"sets"_s, sets}}, {});
         });
}

// one set's stickers, or "recent" / "favorite": {items: [pickerItem]}
void TelegramClient::callStickers(const Call &call)
{
    const Reply reply = call.reply;
    const QString set = call.params.value(u"set"_s).toString();
    QJsonObject req;
    if (set == "recent"_L1)
        req = {{"@type"_L1, u"getRecentStickers"_s}, {"is_attached"_L1, false}};
    else if (set == "favorite"_L1)
        req = {{"@type"_L1, u"getFavoriteStickers"_s}};
    else
        req = {{"@type"_L1, u"getStickerSet"_s}, {"set_id"_L1, set}};
    send(req, [this, reply](const QJsonObject &r) {
        if (type(r) == "error"_L1) {
            reply({}, errorMap(r));
            return;
        }
        QVariantList items;
        const QJsonArray arr = r.value("stickers"_L1).toArray();
        for (const QJsonValue &v : arr)
            items << pickerItem(v.toObject());
        reply({{u"items"_s, items}}, {});
    });
}

// the saved GIFs: {items: [pickerItem]}
void TelegramClient::callAnimations(const Call &call)
{
    const Reply reply = call.reply;
    send(QJsonObject{{"@type"_L1, u"getSavedAnimations"_s}}, [this, reply](const QJsonObject &r) {
        if (type(r) == "error"_L1) {
            reply({}, errorMap(r));
            return;
        }
        QVariantList items;
        const QJsonArray arr = r.value("animations"_L1).toArray();
        for (const QJsonValue &v : arr)
            items << pickerItem(v.toObject());
        reply({{u"items"_s, items}}, {});
    });
}

// --- forwarding and search

// message_forward {message_id, chat_ids}: the message into each chat (as
// forwarded, with its origin); {message_ids} in chat_ids order
void TelegramClient::callMessageForward(const Call &call)
{
    const QStringList targets = call.params.value(u"chat_ids"_s).toStringList();
    if (!call.mid || targets.isEmpty()) {
        call.reply({}, errorMap(tr("Nothing to forward")));
        return;
    }
    auto ids = std::make_shared<QStringList>(QList<QString>(targets.size()));
    auto left = std::make_shared<int>(int(targets.size()));
    auto failed = std::make_shared<QVariantMap>();
    const Reply reply = call.reply;
    for (int i = 0; i < targets.size(); ++i) {
        send(QJsonObject{{"@type"_L1, u"forwardMessages"_s}, {"chat_id"_L1, parseChatId(targets.at(i))},
                         {"from_chat_id"_L1, call.mchat}, {"message_ids"_L1, QJsonArray{call.mid}},
                         {"send_copy"_L1, false}, {"remove_caption"_L1, false}},
             [ids, left, failed, reply, i](const QJsonObject &r) {
                 if (type(r) == "error"_L1) {
                     *failed = errorMap(r);
                 } else {
                     const QJsonArray msgs = r.value("messages"_L1).toArray();
                     if (!msgs.isEmpty() && msgs.first().isObject()) {
                         const QJsonObject m = msgs.first().toObject();
                         (*ids)[i] = messageKey(num(m, "chat_id"_L1), num(m, "id"_L1));
                     }
                 }
                 if (--*left == 0) {
                     if (!failed->isEmpty() && ids->join(QString()).isEmpty())
                         reply({}, *failed);
                     else
                         reply({{u"message_ids"_s, *ids}}, {});
                 }
             });
    }
}

// search_messages {query, chat_id, limit, before}: in one chat, newest
// first; {messages: [MessageRow], more}
void TelegramClient::callSearchMessages(const Call &call)
{
    const QString query = call.params.value(u"query"_s).toString().trimmed();
    if (!call.chat || query.isEmpty()) {
        call.reply({{u"messages"_s, QVariantList()}, {u"more"_s, false}}, {});
        return;
    }
    qint64 beforeChat = 0, before = 0;
    parseMessageId(call.params.value(u"before"_s).toString(), &beforeChat, &before);
    const int limit = std::clamp(call.params.value(u"limit"_s).toInt(), 1, 100);
    const Reply reply = call.reply;
    send(QJsonObject{{"@type"_L1, u"searchChatMessages"_s}, {"chat_id"_L1, call.chat}, {"query"_L1, query},
                     {"from_message_id"_L1, before}, {"offset"_L1, 0}, {"limit"_L1, limit}},
         [this, reply](const QJsonObject &r) {
             if (type(r) == "error"_L1) {
                 reply({}, errorMap(r));
                 return;
             }
             QVariantList rows;
             const QJsonArray msgs = r.value("messages"_L1).toArray();
             for (const QJsonValue &v : msgs) {
                 v2::MessageRow row;
                 fillMessage(v.toObject(), &row);
                 rows << pb::toVariant(row);
             }
             reply({{u"messages"_s, rows}, {u"more"_s, num(r, "next_from_message_id"_L1) != 0}}, {});
         });
}
