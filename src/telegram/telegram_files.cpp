#include "telegram_p.h"

void TelegramClient::playEffect(const QString &messageId, const QJsonObject &sticker)
{
    const QJsonObject f = file(obj(sticker, "sticker"_L1));
    if (f.isEmpty())
        return;
    if (obj(f, "local"_L1).value("is_downloading_completed"_L1).toBool()) {
        Q_EMIT emojiEffect(messageId, str(obj(f, "local"_L1), "path"_L1));
        return;
    }
    // played when it lands, if still fresh (putFile)
    m_effectFiles.insert(f.value("id"_L1).toInt(), messageId);
    m_wanted.remove(f.value("id"_L1).toInt());
    want(f, 32);
}

// a file's path once it is here; else "" and (fetch) on its way, announced
// by pickerFileReady
QString TelegramClient::localPath(const QJsonObject &embedded, bool fetch)
{
    const QJsonObject f = file(embedded);
    if (f.isEmpty())
        return {};
    if (obj(f, "local"_L1).value("is_downloading_completed"_L1).toBool())
        return str(obj(f, "local"_L1), "path"_L1);
    if (fetch) {
        m_pickerFiles.insert(f.value("id"_L1).toInt());
        want(f, 4);
    }
    return {};
}

// A sticker or a GIF (TDLib's sticker / animation) as the picker draws it:
// the file to send (by id, already on Telegram's servers) and a preview:
// a small still picture, the Lottie itself, or the tiny inline one
QVariantMap TelegramClient::pickerItem(const QJsonObject &item)
{
    const bool sticker = type(item) == "sticker"_L1;
    const QJsonObject main = obj(item, sticker ? "sticker"_L1 : "animation"_L1);
    QVariantMap m{{u"kind"_s, sticker ? u"sticker"_s : u"animation"_s},
                  {u"file_id"_s, main.value("id"_L1).toInt()},
                  {u"width"_s, item.value("width"_L1).toInt()},
                  {u"height"_s, item.value("height"_L1).toInt()},
                  {u"duration"_s, item.value("duration"_L1).toInt()},
                  {u"emoji"_s, str(item, "emoji"_L1)}};
    const QJsonObject thumb = obj(item, "thumbnail"_L1);
    const QString thumbFormat = type(obj(thumb, "format"_L1));
    QJsonObject preview;
    bool lottie = false;
    if (thumbFormat == "thumbnailFormatWebp"_L1 || thumbFormat == "thumbnailFormatJpeg"_L1
        || thumbFormat == "thumbnailFormatPng"_L1) {
        preview = obj(thumb, "file"_L1);
    } else if (sticker && type(obj(item, "format"_L1)) == "stickerFormatWebp"_L1) {
        preview = main;
    } else if (sticker && type(obj(item, "format"_L1)) == "stickerFormatTgs"_L1) {
        preview = main;
        lottie = true;
    }
    if (!preview.isEmpty()) {
        m.insert(u"preview_file_id"_s, preview.value("id"_L1).toInt());
        m.insert(u"preview_path"_s, localPath(preview, true));
        m.insert(u"preview_lottie"_s, lottie);
    }
    // a GIF's thumbnail is often a video: its tiny JPEG meanwhile
    const QJsonObject mini = obj(item, "minithumbnail"_L1);
    if (!mini.isEmpty())
        m.insert(u"preview_data"_s, u"data:image/jpeg;base64,"_s + str(mini, "data"_L1));
    return m;
}

void TelegramClient::putFile(const QJsonObject &f)
{
    const int id = f.value("id"_L1).toInt();
    m_files.insert(id, f);
    const bool done = obj(f, "local"_L1).value("is_downloading_completed"_L1).toBool();
    if (done && m_pickerFiles.remove(id))
        Q_EMIT pickerFileReady(id, str(obj(f, "local"_L1), "path"_L1));
    if (done && m_effectFiles.contains(id))
        Q_EMIT emojiEffect(m_effectFiles.take(id), str(obj(f, "local"_L1), "path"_L1));
    const bool active = obj(f, "local"_L1).value("is_downloading_active"_L1).toBool();
    // a file only matters to the rows at the end of a download, or as one starts
    if (!done && !active && !m_fileMessages.contains(id))
        return;
    for (qint64 chat : m_fileChats.value(id))
        chatChanged(chat);
    for (qint64 user : m_fileUsers.value(id)) {
        for (auto it = m_chats.cbegin(); it != m_chats.cend(); ++it) {
            const QJsonObject ct = obj(*it, "type"_L1);
            if (type(ct) == "chatTypePrivate"_L1 && num(ct, "user_id"_L1) == user)
                chatChanged(it.key());
        }
        if (user == m_myId)
            for (Sub &s : m_subs)
                if (s.kind == "self"_L1)
                    sendSelf(s);
    }
    const auto refs = m_fileMessages.value(id);
    for (const auto &ref : refs)
        refreshMessage(ref.first, ref.second);
}

QJsonObject TelegramClient::file(const QJsonObject &embedded) const
{
    const int id = embedded.value("id"_L1).toInt();
    return m_files.value(id, embedded);
}

void TelegramClient::want(const QJsonObject &f, int priority)
{
    const int id = f.value("id"_L1).toInt();
    if (!id || m_wanted.contains(id))
        return;
    const QJsonObject cur = file(f);
    if (obj(cur, "local"_L1).value("is_downloading_completed"_L1).toBool())
        return;
    m_wanted.insert(id);
    send(QJsonObject{{"@type"_L1, u"downloadFile"_s}, {"file_id"_L1, id}, {"priority"_L1, priority},
                     {"offset"_L1, 0}, {"limit"_L1, 0}, {"synchronous"_L1, false}});
}

QString TelegramClient::avatarOfUser(qint64 userId)
{
    const QJsonObject user = m_users.value(userId);
    const QJsonObject small = obj(obj(user, "profile_photo"_L1), "small"_L1);
    if (small.isEmpty())
        return {};
    m_fileUsers[small.value("id"_L1).toInt()].insert(userId);
    const QJsonObject f = file(small);
    if (obj(f, "local"_L1).value("is_downloading_completed"_L1).toBool())
        return str(obj(f, "local"_L1), "path"_L1);
    want(small);
    return {};
}

QString TelegramClient::avatarOfChat(const QJsonObject &chat)
{
    const QJsonObject small = obj(obj(chat, "photo"_L1), "small"_L1);
    if (small.isEmpty())
        return {};
    m_fileChats[small.value("id"_L1).toInt()].insert(num(chat, "id"_L1));
    const QJsonObject f = file(small);
    if (obj(f, "local"_L1).value("is_downloading_completed"_L1).toBool())
        return str(obj(f, "local"_L1), "path"_L1);
    want(small);
    return {};
}

QJsonObject TelegramClient::mainFile(const QJsonObject &c) const
{
    // where each kind keeps its file: the keys to follow from the content
    static const QHash<QString, QList<QLatin1StringView>> paths = {
        {u"messageVideo"_s,         {"video"_L1, "video"_L1}},
        {u"messageAnimation"_s,     {"animation"_L1, "animation"_L1}},
        {u"messageVoiceNote"_s,     {"voice_note"_L1, "voice"_L1}},
        {u"messageVideoNote"_s,     {"video_note"_L1, "video"_L1}},
        {u"messageAudio"_s,         {"audio"_L1, "audio"_L1}},
        {u"messageDocument"_s,      {"document"_L1, "document"_L1}},
        {u"messageSticker"_s,       {"sticker"_L1, "sticker"_L1}},
        {u"messageAnimatedEmoji"_s, {"animated_emoji"_L1, "sticker"_L1, "sticker"_L1}},
    };

    const QString t = type(c);
    // a photo's file is in its largest size: not a fixed path
    if (t == "messagePhoto"_L1) {
        const QJsonArray sizes = obj(c, "photo"_L1).value("sizes"_L1).toArray();
        return sizes.isEmpty() ? QJsonObject() : obj(sizes.last().toObject(), "photo"_L1);
    }
    const auto it = paths.constFind(t);
    if (it == paths.cend())
        return {};
    QJsonObject o = c;
    for (const QLatin1StringView key : *it)
        o = obj(o, key);
    return o;
}

void TelegramClient::fillMedia(const QJsonObject &fileObj, v2::Media *media, const QString &mime, int w, int h,
                               int durationSecs, const QJsonObject &thumbFile)
{
    const QJsonObject f = file(fileObj);
    const QJsonObject local = obj(f, "local"_L1);
    media->set_mime(sd(mime));
    media->set_width(uint(std::max(0, w)));
    media->set_height(uint(std::max(0, h)));
    media->set_size_bytes(quint64(std::max<qint64>(num(f, "size"_L1), num(f, "expected_size"_L1))));
    media->set_duration_ms(qint64(durationSecs) * 1000);
    if (local.value("is_downloading_completed"_L1).toBool())
        media->set_path(sd(str(local, "path"_L1)));
    media->set_downloading(local.value("is_downloading_active"_L1).toBool());
    if (!thumbFile.isEmpty()) {
        const QJsonObject tf = file(thumbFile);
        if (obj(tf, "local"_L1).value("is_downloading_completed"_L1).toBool())
            media->set_thumbnail_path(sd(str(obj(tf, "local"_L1), "path"_L1)));
        else
            want(thumbFile, 2);
    }
}

// ---------------------------------------------------------------- storage

void TelegramClient::filesSize(std::function<void(qint64)> done)
{
    if (!m_client || !isConnected()) {
        done(-1);
        return;
    }
    send(QJsonObject{{"@type"_L1, u"getStorageStatisticsFast"_s}}, [done](const QJsonObject &r) {
        done(r.value("@type"_L1).toString() == "storageStatisticsFast"_L1
                 ? qint64(r.value("files_size"_L1).toDouble()) : -1);
    });
}

void TelegramClient::trimFiles(qint64 maxBytes, std::function<void(qint64)> done)
{
    if (!m_client || !isConnected()) {
        done(-1);
        return;
    }
    const bool all = maxBytes <= 0;
    // only the size counts: no age or count limit of TDLib's own (their
    // defaults would take files of a day or more regardless); a file used
    // in the last hour stays, unless everything goes
    send(QJsonObject{
             {"@type"_L1, u"optimizeStorage"_s},
             {"size"_L1, double(std::max<qint64>(0, maxBytes))},
             {"ttl"_L1, all ? 0 : 315360000},
             {"count"_L1, all ? 0 : 1 << 30},
             {"immunity_delay"_L1, all ? 0 : 3600},
             {"file_types"_L1, QJsonArray()},
             {"chat_ids"_L1, QJsonArray()},
             {"exclude_chat_ids"_L1, QJsonArray()},
             {"return_deleted_file_statistics"_L1, false},
             {"chat_limit"_L1, 0},
         },
         [this, done](const QJsonObject &r) {
             if (r.value("@type"_L1).toString() == "error"_L1) {
                 qCWarning(lcTg) << "optimizeStorage:" << r.value("message"_L1).toString();
                 done(-1);
                 return;
             }
             filesSize(done);
         });
}
