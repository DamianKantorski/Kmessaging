#include "linkpreviews.h"
#include "telegram_p.h"

// A message's content as one line of text: the chat list, quotes,
// notifications and system rows. A free function, since it needs nothing of
// the client; its strings keep the TelegramClient context, so the
// translations made while it was a member still apply.
QString tg::preview(const QJsonObject &content)
{
    // types shown by a fixed label; captioned: the caption follows, if any
    struct Label { const char *text; bool captioned; };
    static const QHash<QString, Label> labels = {
        {u"messagePhoto"_s,                {QT_TRANSLATE_NOOP("TelegramClient", "📷 Photo"), true}},
        {u"messageVideo"_s,                {QT_TRANSLATE_NOOP("TelegramClient", "🎥 Video"), true}},
        {u"messageAnimation"_s,            {QT_TRANSLATE_NOOP("TelegramClient", "GIF"), true}},
        {u"messageVoiceNote"_s,            {QT_TRANSLATE_NOOP("TelegramClient", "🎤 Voice message"), true}},
        {u"messageVideoNote"_s,            {QT_TRANSLATE_NOOP("TelegramClient", "📹 Video message"), false}},
        {u"messageLocation"_s,             {QT_TRANSLATE_NOOP("TelegramClient", "📍 Location"), false}},
        {u"messageVenue"_s,                {QT_TRANSLATE_NOOP("TelegramClient", "📍 Location"), false}},
        {u"messageContact"_s,              {QT_TRANSLATE_NOOP("TelegramClient", "👤 Contact"), false}},
        {u"messageCall"_s,                 {QT_TRANSLATE_NOOP("TelegramClient", "📞 Call"), false}},
        {u"messagePinMessage"_s,           {QT_TRANSLATE_NOOP("TelegramClient", "Pinned a message"), false}},
        {u"messageChatAddMembers"_s,       {QT_TRANSLATE_NOOP("TelegramClient", "Added members"), false}},
        {u"messageChatJoinByLink"_s,       {QT_TRANSLATE_NOOP("TelegramClient", "Joined the group"), false}},
        {u"messageChatJoinByRequest"_s,    {QT_TRANSLATE_NOOP("TelegramClient", "Joined the group"), false}},
        {u"messageChatDeleteMember"_s,     {QT_TRANSLATE_NOOP("TelegramClient", "Left the group"), false}},
        {u"messageChatChangePhoto"_s,      {QT_TRANSLATE_NOOP("TelegramClient", "Changed the group picture"), false}},
        {u"messageBasicGroupChatCreate"_s, {QT_TRANSLATE_NOOP("TelegramClient", "Created the group"), false}},
        {u"messageSupergroupChatCreate"_s, {QT_TRANSLATE_NOOP("TelegramClient", "Created the group"), false}},
        {u"messageContactRegistered"_s,    {QT_TRANSLATE_NOOP("TelegramClient", "Joined Telegram"), false}},
        {u"messageScreenshotTaken"_s,      {QT_TRANSLATE_NOOP("TelegramClient", "Took a screenshot"), false}},
    };

    const QString t = type(content);
    const QString caption = str(obj(content, "caption"_L1), "text"_L1);
    auto with = [&caption](const QString &label) { return caption.isEmpty() ? label : label + u' ' + caption; };

    if (const auto it = labels.constFind(t); it != labels.cend())
    {
        const QString label = QCoreApplication::translate("TelegramClient", it->text);
        return it->captioned ? with(label) : label;
    }

    // text built from the content (explicit context: lupdate would file a
    // tr() here under "tg")
    if (t == "messageText"_L1)
        return str(obj(content, "text"_L1), "text"_L1);
    if (t == "messageAudio"_L1) {
        const QString title = str(obj(content, "audio"_L1), "title"_L1);
        return with(QCoreApplication::translate("TelegramClient", "🎵 %1")
                        .arg(title.isEmpty() ? QCoreApplication::translate("TelegramClient", "Audio") : title));
    }
    if (t == "messageDocument"_L1)
        return with(u"📄 "_s + str(obj(content, "document"_L1), "file_name"_L1));
    if (t == "messageSticker"_L1)
        return str(obj(content, "sticker"_L1), "emoji"_L1) + u' '
               + QCoreApplication::translate("TelegramClient", "Sticker");
    if (t == "messageAnimatedEmoji"_L1)
        return str(content, "emoji"_L1);
    if (t == "messagePoll"_L1)
        return QCoreApplication::translate("TelegramClient", "📊 %1")
            .arg(str(obj(obj(content, "poll"_L1), "question"_L1), "text"_L1));
    if (t == "messageChatChangeTitle"_L1)
        return QCoreApplication::translate("TelegramClient", "Changed the name to “%1”").arg(str(content, "title"_L1));
    return QCoreApplication::translate("TelegramClient", "Message not supported yet");
}

// Telegram's formatted text (text + entities, offsets in UTF-16 units like
// QString's) as StyledText. Entities nest but never cross. Spoilers are left
// as U+0005 n U+0006 ... U+0007 for the bubble, which hides them until
// clicked; a quote's lines start with a bar.
static QString entitiesHtml(const QJsonObject &formatted)
{
    const QString text = str(formatted, "text"_L1);
    const QJsonArray entities = formatted.value("entities"_L1).toArray();
    if (entities.isEmpty())
        return {};
    struct Span {
        int from, to;
        QString open, close;
        bool quote = false;
    };
    QList<Span> spans;
    int spoilers = 0;
    // Simple entities are data-driven. Entities requiring URL construction,
    // spoiler IDs or quote-aware line handling stay in the specialized path.
    struct EntityFormat { const char *open; const char *close; };
    static const QHash<QString, EntityFormat> formats = {
        {u"textEntityTypeBold"_s,          {"<b>",  "</b>"}},
        {u"textEntityTypeItalic"_s,        {"<i>",  "</i>"}},
        {u"textEntityTypeUnderline"_s,     {"<u>",  "</u>"}},
        {u"textEntityTypeStrikethrough"_s, {"<s>",  "</s>"}},
        {u"textEntityTypeCode"_s,           {"<tt>", "</tt>"}},
        {u"textEntityTypePre"_s,            {"<tt>", "</tt>"}},
        {u"textEntityTypePreCode"_s,        {"<tt>", "</tt>"}},
        {u"textEntityTypeBotCommand"_s,     {"<b>",  "</b>"}},
        {u"textEntityTypeHashtag"_s,        {"<b>",  "</b>"}},
        {u"textEntityTypeCashtag"_s,        {"<b>",  "</b>"}}
    };
    for (const QJsonValue &v : entities) {
        const QJsonObject e = v.toObject();
        const int from = e.value("offset"_L1).toInt();
        const int to = from + e.value("length"_L1).toInt();
        if (from < 0 || to > text.size() || to <= from)
            continue;
        const QJsonObject et = obj(e, "type"_L1);
        const QString t = type(et);
        const QString piece = text.mid(from, to - from);
        auto link = [&](const QString &href) {
            spans.append({from, to, u"<a href=\"%1\">"_s.arg(href.toHtmlEscaped()), u"</a>"_s});
        };
        if (const auto it = formats.constFind(t); it != formats.cend()) {
            spans.append({from, to, QString::fromLatin1(it->open), QString::fromLatin1(it->close)});
        } else if (t == "textEntityTypeSpoiler"_L1) {
            spans.append({from, to, QChar(5) + QString::number(spoilers++) + QChar(6), QString(QChar(7))});
        } else if (t == "textEntityTypeBlockQuote"_L1 || t == "textEntityTypeExpandableBlockQuote"_L1) {
            spans.append({from, to, u"<i>\u258d "_s, u"</i>"_s, true});
        } else if (t == "textEntityTypeTextUrl"_L1) {
            link(str(et, "url"_L1));
        } else if (t == "textEntityTypeUrl"_L1) {
            link(piece.contains("://"_L1) ? piece : u"http://"_s + piece);
        } else if (t == "textEntityTypeEmailAddress"_L1) {
            link(u"mailto:"_s + piece);
        } else if (t == "textEntityTypePhoneNumber"_L1) {
            link(u"tel:"_s + piece);
        } else if (t == "textEntityTypeMention"_L1) {
            link(u"https://t.me/"_s + piece.mid(1));
        } else if (t == "textEntityTypeMentionName"_L1) {
            link(u"tg-user:"_s + QString::number(num(et, "user_id"_L1)));
        }
    }
    if (spans.isEmpty())
        return {};
    // outer ones first where they start together
    std::stable_sort(spans.begin(), spans.end(), [](const Span &a, const Span &b) {
        return a.from != b.from ? a.from < b.from : a.to > b.to;
    });
    QString out;
    QList<const Span *> open;
    int quotes = 0;
    qsizetype next = 0;
    for (int i = 0; i <= text.size(); ++i) {
        // close what ends here, innermost first
        while (!open.isEmpty() && open.last()->to == i) {
            out += open.last()->close;
            quotes -= open.last()->quote ? 1 : 0;
            open.removeLast();
        }
        while (next < spans.size() && spans.at(next).from == i) {
            const Span &sp = spans.at(next++);
            // one crossing the open one (not meant to happen): left out
            if (!open.isEmpty() && sp.to > open.last()->to)
                continue;
            out += sp.open;
            quotes += sp.quote ? 1 : 0;
            open.append(&sp);
        }
        if (i == text.size())
            break;
        const QChar c = text.at(i);
        if (c == u'\n')
            out += quotes > 0 ? u"<br>\u258d "_s : u"<br>"_s;
        else if (c == u'<')
            out += "&lt;"_L1;
        else if (c == u'>')
            out += "&gt;"_L1;
        else if (c == u'&')
            out += "&amp;"_L1;
        else
            out += c;
    }
    return out;
}

void TelegramClient::fillMessage(const QJsonObject &m, v2::MessageRow *row)
{
    const qint64 chat = num(m, "chat_id"_L1);
    const qint64 id = num(m, "id"_L1);
    const QJsonObject chatObj = m_chats.value(chat);
    row->set_id(sd(messageKey(chat, id)));
    row->set_chat_id(sd(chatKey(chat)));
    row->set_chat_name(sd(str(chatObj, "title"_L1)));
    fillPerson(obj(m, "sender_id"_L1), row->mutable_sender());
    const bool out = m.value("is_outgoing"_L1).toBool();
    row->set_from_me(out);
    row->set_t_ms(num(m, "date"_L1) * 1000);
    if (out) {
        // Static TDLib state mapping. READ/SENT remain derived from the chat's
        // last_read_outbox_message_id because they are not sending_state values.
        static const QHash<QString, v2::MessageStatus> sendingStatuses = {
            {u"messageSendingStatePending"_s, v2::MESSAGE_STATUS_PENDING},
            {u"messageSendingStateFailed"_s,  v2::MESSAGE_STATUS_FAILED}
        };
        const QString sendingState = type(obj(m, "sending_state"_L1));
        const auto statusIt = sendingStatuses.constFind(sendingState);
        if (statusIt != sendingStatuses.cend())
            row->set_status(statusIt.value());
        else
            row->set_status(id <= num(chatObj, "last_read_outbox_message_id"_L1) ? v2::MESSAGE_STATUS_READ
                                                                                 : v2::MESSAGE_STATUS_SENT);
        // Telegram takes edits for two days
        if (row->status() != v2::MESSAGE_STATUS_PENDING)
            row->set_edit_until_ms((num(m, "date"_L1) + 48 * 3600) * 1000);
    }
    row->set_edited(num(m, "edit_date"_L1) > 0);
    row->set_forwarded(m.contains("forward_info"_L1) && !obj(m, "forward_info"_L1).isEmpty());
    // photos and videos sent as one album share it (a 64-bit number, as a
    // string; "0" for none)
    if (const QString album = m.value("media_album_id"_L1).toVariant().toString(); !album.isEmpty() && album != "0"_L1) {
        row->set_album_key(album.toStdString());
        row->set_album_order(qint64(m.value("id"_L1).toDouble()));
    }
    if (m.value("is_pinned"_L1).toBool())
        row->set_pinned_until_ms(std::numeric_limits<qint64>::max());

    // reactions
    const QJsonArray reactions = obj(obj(m, "interaction_info"_L1), "reactions"_L1).value("reactions"_L1).toArray();
    for (const QJsonValue &v : reactions) {
        const QJsonObject r = v.toObject();
        const QJsonObject rt = obj(r, "type"_L1);
        if (type(rt) != "reactionTypeEmoji"_L1)
            continue;
        auto *rc = row->add_reaction_counts();
        rc->set_emoji(sd(str(rt, "emoji"_L1)));
        rc->set_count(uint(r.value("total_count"_L1).toInt()));
        rc->set_mine(r.value("is_chosen"_L1).toBool());
    }

    // what it answers
    const QJsonObject reply = obj(m, "reply_to"_L1);
    if (type(reply) == "messageReplyToMessage"_L1) {
        const qint64 rchat = num(reply, "chat_id"_L1) ? num(reply, "chat_id"_L1) : chat;
        const qint64 rid = num(reply, "message_id"_L1);
        auto *q = row->mutable_reply_to();
        q->set_message_id(sd(messageKey(rchat, rid)));
        QJsonObject quoted = findMessage(rchat, rid);
        if (quoted.isEmpty() && rid) {
            const auto key = qMakePair(rchat, rid);
            quoted = m_quoted.value(key);
            if (quoted.isEmpty() && !m_quoting.contains(key)) {
                m_quoting.insert(key);
                send(QJsonObject{{"@type"_L1, u"getMessage"_s}, {"chat_id"_L1, rchat}, {"message_id"_L1, rid}},
                     [this, key, chat, id](const QJsonObject &r) {
                         if (type(r) != "message"_L1)
                             return;
                         m_quoted.insert(key, r);
                         refreshMessage(chat, id);
                     });
            }
        }
        if (!quoted.isEmpty()) {
            fillPerson(obj(quoted, "sender_id"_L1), q->mutable_sender());
            const QString quoteText = str(obj(reply, "quote"_L1).value("text"_L1).toObject(), "text"_L1);
            q->set_text(sd((quoteText.isEmpty() ? preview(obj(quoted, "content"_L1)) : quoteText).left(300)));
            fillQuotePicture(obj(quoted, "content"_L1), q, chat, id);
        }
    }

    // the body
    const QJsonObject c = obj(m, "content"_L1);
    const QString t = type(c);
    const QString caption = str(obj(c, "caption"_L1), "text"_L1);
    // a caption's formatting (the text's is set with it below)
    if (!obj(c, "caption"_L1).isEmpty())
        row->set_text_html(sd(entitiesHtml(obj(c, "caption"_L1))));
    row->set_fallback(sd(preview(c)));
    const QJsonObject mf = mainFile(c);
    if (!mf.isEmpty())
        m_fileMessages[mf.value("id"_L1).toInt()].insert({chat, id});
    auto track = [this, chat, id](const QJsonObject &f) {
        if (!f.isEmpty())
            m_fileMessages[f.value("id"_L1).toInt()].insert({chat, id});
        return f;
    };

    if (t == "messageText"_L1) {
        row->set_text(sd(str(obj(c, "text"_L1), "text"_L1)));
        row->set_text_html(sd(entitiesHtml(obj(c, "text"_L1))));
        auto *tb = row->mutable_text_body();
        const QJsonObject lp = obj(c, "link_preview"_L1);
        if (!lp.isEmpty()) {
            auto *p = tb->mutable_link_preview();
            p->set_url(sd(str(lp, "url"_L1)));
            p->set_host(sd(str(lp, "site_name"_L1)));
            p->set_title(sd(str(lp, "title"_L1)));
            p->set_description(sd(str(obj(lp, "description"_L1), "text"_L1)));
        }
    } else if (t == "messagePhoto"_L1) {
        row->set_text(sd(caption));
        const QJsonArray sizes = obj(c, "photo"_L1).value("sizes"_L1).toArray();
        if (!sizes.isEmpty()) {
            const QJsonObject big = sizes.last().toObject();
            // a size near what a bubble shows, fetched by itself
            QJsonObject thumb = sizes.first().toObject();
            for (const QJsonValue &v : sizes)
                if (v.toObject().value("width"_L1).toInt() <= 1280)
                    thumb = v.toObject();
            fillMedia(obj(big, "photo"_L1), row->mutable_image()->mutable_media(), u"image/jpeg"_s,
                      big.value("width"_L1).toInt(), big.value("height"_L1).toInt(), 0,
                      track(obj(thumb, "photo"_L1)));
        } else {
            row->mutable_image();
        }
    } else if (t == "messageVideo"_L1 || t == "messageAnimation"_L1) {
        row->set_text(sd(caption));
        const bool anim = t == "messageAnimation"_L1;
        const QJsonObject v = obj(c, anim ? "animation"_L1 : "video"_L1);
        auto *media = anim ? row->mutable_gif()->mutable_media() : row->mutable_video()->mutable_media();
        fillMedia(obj(v, anim ? "animation"_L1 : "video"_L1), media, str(v, "mime_type"_L1),
                  v.value("width"_L1).toInt(), v.value("height"_L1).toInt(), v.value("duration"_L1).toInt(),
                  track(obj(obj(v, "thumbnail"_L1), "file"_L1)));
    } else if (t == "messageVideoNote"_L1) {
        const QJsonObject v = obj(c, "video_note"_L1);
        fillMedia(obj(v, "video"_L1), row->mutable_video_note()->mutable_media(), u"video/mp4"_s,
                  v.value("length"_L1).toInt(), v.value("length"_L1).toInt(), v.value("duration"_L1).toInt(),
                  track(obj(obj(v, "thumbnail"_L1), "file"_L1)));
    } else if (t == "messageVoiceNote"_L1) {
        row->set_text(sd(caption));
        const QJsonObject v = obj(c, "voice_note"_L1);
        auto *voice = row->mutable_voice();
        fillMedia(obj(v, "voice"_L1), voice->mutable_media(), str(v, "mime_type"_L1), 0, 0,
                  v.value("duration"_L1).toInt(), {});
        const QByteArray w = waveform(str(v, "waveform"_L1));
        voice->set_waveform(std::string(w.constData(), size_t(w.size())));
        voice->set_played(c.value("is_listened"_L1).toBool() || out);
    } else if (t == "messageAudio"_L1) {
        row->set_text(sd(caption));
        const QJsonObject a = obj(c, "audio"_L1);
        fillMedia(obj(a, "audio"_L1), row->mutable_audio()->mutable_media(), str(a, "mime_type"_L1), 0, 0,
                  a.value("duration"_L1).toInt(), track(obj(obj(a, "album_cover_thumbnail"_L1), "file"_L1)));
    } else if (t == "messageDocument"_L1) {
        row->set_text(sd(caption));
        const QJsonObject d = obj(c, "document"_L1);
        auto *doc = row->mutable_document();
        fillMedia(obj(d, "document"_L1), doc->mutable_media(), str(d, "mime_type"_L1), 0, 0, 0,
                  track(obj(obj(d, "thumbnail"_L1), "file"_L1)));
        doc->set_filename(sd(str(d, "file_name"_L1)));
    } else if (t == "messageAnimatedEmoji"_L1 && obj(obj(c, "animated_emoji"_L1), "sticker"_L1).isEmpty()) {
        // an emoji without an animation of its own: a big emoji, as text
        row->set_text(sd(str(c, "emoji"_L1)));
        row->mutable_text_body();
    } else if (t == "messageSticker"_L1 || t == "messageAnimatedEmoji"_L1) {
        const bool emoji = t == "messageAnimatedEmoji"_L1;
        const QJsonObject st = obj(emoji ? obj(c, "animated_emoji"_L1) : c, "sticker"_L1);
        const QString fmt = type(obj(st, "format"_L1));
        auto *sticker = row->mutable_sticker();
        sticker->set_sticker_id(sd(QString::number(num(st, "id"_L1))));
        if (fmt == "stickerFormatWebp"_L1) {
            // small enough to fetch with the message
            want(obj(st, "sticker"_L1), 3);
            fillMedia(obj(st, "sticker"_L1), sticker->mutable_media(), u"image/webp"_s, st.value("width"_L1).toInt(),
                      st.value("height"_L1).toInt(), 0, {});
        } else {
            // Lottie (TGS) and WebM stickers, small too: the file to play,
            // and the still picture to show until it plays (or if it can't)
            const bool lottie = fmt == "stickerFormatTgs"_L1;
            want(obj(st, "sticker"_L1), 3);
            fillMedia(obj(st, "sticker"_L1), sticker->mutable_media(),
                      lottie ? u"application/x-tgsticker"_s : u"video/webm"_s, st.value("width"_L1).toInt(),
                      st.value("height"_L1).toInt(), 0, track(obj(obj(st, "thumbnail"_L1), "file"_L1)));
            sticker->set_animated(true);
            sticker->set_lottie(lottie);
        }
        if (emoji)
            sticker->set_animated_emoji(sd(str(c, "emoji"_L1)));
    } else if (t.startsWith("messageChat"_L1) || t == "messagePinMessage"_L1 || t == "messageBasicGroupChatCreate"_L1
               || t == "messageSupergroupChatCreate"_L1 || t == "messageContactRegistered"_L1
               || t == "messageScreenshotTaken"_L1) {
        QString who = personName(obj(m, "sender_id"_L1));
        if (out)
            who = tr("You");
        row->mutable_system()->set_text(sd(who.isEmpty() ? preview(c) : who + u' ' + preview(c).left(1).toLower() + preview(c).mid(1)));
    } else {
        row->set_text(sd(caption));
        row->mutable_unsupported();
    }
}

// --- views

void TelegramClient::fetchHistory(quint64 subId, qint64 fromId, int need)
{
    auto it = m_subs.find(subId);
    if (it == m_subs.end())
        return;
    it->loading = true;
    const QJsonObject req{{"@type"_L1, u"getChatHistory"_s}, {"chat_id"_L1, it->chatId},
                          {"from_message_id"_L1, fromId},  {"offset"_L1, 0},
                          {"limit"_L1, std::min(need, 100)}, {"only_local"_L1, false}};
    send(req, [this, subId, need](const QJsonObject &r) {
        auto it = m_subs.find(subId);
        if (it == m_subs.end())
            return;
        Sub &s = *it;
        v2::ViewUpdate u;
        int got = 0;
        if (type(r) == "messages"_L1) {
            const QJsonArray msgs = r.value("messages"_L1).toArray();
            // all of them in the window first: a reply finds what it quotes
            // even when that came later in the same answer
            QList<QJsonObject> batch;
            for (const QJsonValue &v : msgs) {
                const QJsonObject m = v.toObject();
                if (m.isEmpty())
                    continue;
                if (!s.messages.contains(num(m, "id"_L1)))
                    ++got;
                s.messages.insert(num(m, "id"_L1), m);
                batch << m;
            }
            for (const QJsonObject &m : std::as_const(batch))
                upsertMessage(s, m, u);
            // replies already shown whose quote just arrived
            QSet<qint64> arrived;
            for (const QJsonObject &m : std::as_const(batch))
                arrived.insert(num(m, "id"_L1));
            QList<QJsonObject> quoting;
            for (auto m = s.messages.cbegin(); m != s.messages.cend(); ++m)
                if (!arrived.contains(m.key()) && arrived.contains(num(obj(*m, "reply_to"_L1), "message_id"_L1)))
                    quoting << m.value();
            for (const QJsonObject &m : std::as_const(quoting))
                upsertMessage(s, m, u);
        }
        if (got > 0 && got < need && !s.messages.isEmpty()) {
            // TDLib answers from what it has first; ask on for the rest
            if (u.changes_size())
                emitUpdate(s, u);
            fetchHistory(subId, s.messages.firstKey(), need - got);
            return;
        }
        s.loading = false;
        s.exhausted = got == 0;
        u.mutable_ready()->set_exhausted(s.exhausted);
        emitUpdate(s, u);
    });
}

// what of a quoted message can be seen: its photo, the film's still, the
// picture of its link's card. Fetched for the answer that shows it
void TelegramClient::fillQuotePicture(const QJsonObject &c, v2::Quote *q, qint64 chat, qint64 answer)
{
    const QString t = type(c);
    const auto show = [&](const QJsonObject &f) {
        if (f.isEmpty())
            return false;
        m_fileMessages[f.value("id"_L1).toInt()].insert({chat, answer});
        const QJsonObject local = obj(file(f), "local"_L1);
        if (local.value("is_downloading_completed"_L1).toBool())
            q->set_thumbnail_path(sd(str(local, "path"_L1)));
        else
            want(f, 2);
        return true;
    };
    // the smallest that is sharp in a quote
    const auto photo = [&](const QJsonObject &p) {
        QJsonObject best;
        for (const QJsonValue &v : p.value("sizes"_L1).toArray())
            if (best.isEmpty() || best.value("width"_L1).toInt() < 200)
                best = v.toObject();
        return show(obj(best, "photo"_L1));
    };
    // a file of a kind, with a picture of its own or (a film) without
    const auto film = [&](const QJsonObject &v, QLatin1StringView key) {
        q->set_video(true);
        if (show(obj(obj(v, "thumbnail"_L1), "file"_L1)))
            return;
        const QJsonObject local = obj(file(obj(v, key)), "local"_L1);
        if (local.value("is_downloading_completed"_L1).toBool())
            q->set_video_path(sd(str(local, "path"_L1)));
    };
    if (t == "messagePhoto"_L1) {
        photo(obj(c, "photo"_L1));
    } else if (t == "messageVideo"_L1) {
        film(obj(c, "video"_L1), "video"_L1);
    } else if (t == "messageAnimation"_L1) {
        film(obj(c, "animation"_L1), "animation"_L1);
    } else if (t == "messageVideoNote"_L1) {
        film(obj(c, "video_note"_L1), "video"_L1);
    } else if (t == "messageDocument"_L1) {
        show(obj(obj(obj(c, "document"_L1), "thumbnail"_L1), "file"_L1));
    } else if (t == "messageSticker"_L1) {
        show(obj(obj(obj(c, "sticker"_L1), "thumbnail"_L1), "file"_L1));
    } else if (t == "messageText"_L1) {
        q->set_link(sd(LinkPreviews::firstUrl(str(obj(c, "text"_L1), "text"_L1))));
        const QJsonObject lp = obj(c, "link_preview"_L1);
        q->set_link_title(sd(str(lp, "title"_L1)));
        // (which kind of page it is says what its picture is called)
        const QJsonObject page = obj(lp, "type"_L1);
        for (const auto key : {"photo"_L1, "cover"_L1, "thumbnail"_L1})
            if (const QJsonObject p = obj(page, key); photo(p) || show(obj(p, "file"_L1)))
                return;
        for (const auto key : {"video"_L1, "animation"_L1, "document"_L1})
            if (show(obj(obj(obj(page, key), "thumbnail"_L1), "file"_L1)))
                return;
    }
}

void TelegramClient::upsertMessage(Sub &sub, const QJsonObject &m, v2::ViewUpdate &u)
{
    const qint64 id = num(m, "id"_L1);
    sub.messages.insert(id, m);
    auto *up = u.add_changes()->mutable_upsert();
    up->set_id(sd(messageKey(sub.chatId, id)));
    up->set_sort(be64(quint64(id)));
    fillMessage(m, up->mutable_message());
}

void TelegramClient::refreshMessage(qint64 chatId, qint64 messageId)
{
    for (Sub &s : m_subs) {
        if (s.kind != "messages"_L1 || s.chatId != chatId)
            continue;
        auto it = s.messages.constFind(messageId);
        if (it == s.messages.cend()) {
            // a reply to it may sit in the window
            QList<QJsonObject> replies;
            for (auto m = s.messages.cbegin(); m != s.messages.cend(); ++m)
                if (num(obj(*m, "reply_to"_L1), "message_id"_L1) == messageId)
                    replies << m.value();
            v2::ViewUpdate u;
            for (const QJsonObject &m : std::as_const(replies))
                upsertMessage(s, m, u);
            if (u.changes_size())
                emitUpdate(s, u);
            continue;
        }
        const QJsonObject m = it.value();
        v2::ViewUpdate u;
        upsertMessage(s, m, u);
        emitUpdate(s, u);
    }
}

QJsonObject TelegramClient::findMessage(qint64 chat, qint64 msg) const
{
    for (const Sub &s : m_subs) {
        if (s.kind == "messages"_L1 && s.chatId == chat) {
            auto it = s.messages.constFind(msg);
            if (it != s.messages.cend())
                return it.value();
        }
    }
    const QJsonObject last = obj(m_chats.value(chat), "last_message"_L1);
    if (num(last, "id"_L1) == msg)
        return last;
    return m_quoted.value({chat, msg});
}

void TelegramClient::sendTyping(qint64 chatId)
{
    const auto who = m_typing.value(chatId);
    for (Sub &sub : m_subs) {
        if (sub.kind != "typing"_L1)
            continue;
        v2::ViewUpdate u;
        if (who.isEmpty()) {
            u.add_changes()->mutable_remove()->set_id(sd(chatKey(chatId)));
        } else {
            auto *up = u.add_changes()->mutable_upsert();
            up->set_id(sd(chatKey(chatId)));
            auto *row = up->mutable_typing();
            row->set_chat_id(sd(chatKey(chatId)));
            for (auto it = who.cbegin(); it != who.cend(); ++it) {
                auto *t = row->add_typists();
                fillPerson(QJsonDocument::fromJson(it.key().toUtf8()).object(), t->mutable_person());
                t->set_recording(it.value().first);
            }
        }
        emitUpdate(sub, u);
    }
    if (who.isEmpty())
        m_typing.remove(chatId);
}

void TelegramClient::notifyMessage(const QJsonObject &m)
{
    const qint64 chat = num(m, "chat_id"_L1);
    const QJsonObject c = m_chats.value(chat);
    if (c.isEmpty() || !m_chatsLoaded)
        return;
    if (obj(c, "notification_settings"_L1).value("mute_for"_L1).toInt() > 0)
        return;
    m_notified.insert(chat, m);
    for (Sub &sub : m_subs) {
        if (sub.kind != "notifications"_L1)
            continue;
        v2::ViewUpdate u;
        auto *up = u.add_changes()->mutable_upsert();
        up->set_id(sd(chatKey(chat)));
        auto *n = up->mutable_notification();
        n->set_id(sd(chatKey(chat)));
        n->set_chat_id(sd(chatKey(chat)));
        n->set_message_id(sd(messageKey(chat, num(m, "id"_L1))));
        n->set_title(sd(str(c, "title"_L1)));
        n->set_body(sd(preview(obj(m, "content"_L1))));
        fillPerson(obj(m, "sender_id"_L1), n->mutable_sender());
        n->set_avatar_path(sd(avatarOfChat(c)));
        n->set_count(uint(std::max(1, c.value("unread_count"_L1).toInt() + 1)));
        n->set_t_ms(num(m, "date"_L1) * 1000);
        n->set_sound(true);
        emitUpdate(sub, u);
    }
}

void TelegramClient::dropNotification(qint64 chatId)
{
    if (!m_notified.remove(chatId))
        return;
    for (Sub &sub : m_subs) {
        if (sub.kind != "notifications"_L1)
            continue;
        v2::ViewUpdate u;
        u.add_changes()->mutable_remove()->set_id(sd(chatKey(chatId)));
        emitUpdate(sub, u);
    }
}

// --- login
