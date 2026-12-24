#include "telegram_p.h"

void TelegramClient::loadChats(const QString &list)
{
    send(QJsonObject{{"@type"_L1, u"loadChats"_s}, {"chat_list"_L1, listObject(list)}, {"limit"_L1, 200}},
         [this, list](const QJsonObject &r) {
             if (type(r) == "error"_L1) {
                 // 404: all of them are here
                 if (list == "chatListMain"_L1 && !m_chatsLoaded) {
                     m_chatsLoaded = true;
                     for (Sub &s : m_subs)
                         if (s.kind == "chats"_L1)
                             fullChats(s);
                 }
                 return;
             }
             loadChats(list);
         });
}

// each folder's chats, once: their positions in it come with them
void TelegramClient::loadFolders()
{
    for (const QVariant &v : std::as_const(m_folders)) {
        const QString key = u"chatListFolder:%1"_s.arg(v.toMap().value(u"id"_s).toInt());
        if (m_loadedLists.contains(key))
            continue;
        m_loadedLists.insert(key);
        loadChats(key);
    }
}

// --- the updates

void TelegramClient::putChat(const QJsonObject &chat)
{
    const qint64 id = num(chat, "id"_L1);
    m_chats.insert(id, chat);
    chatChanged(id);
}

void TelegramClient::putUser(const QJsonObject &user)
{
    const qint64 id = num(user, "id"_L1);
    m_users.insert(id, user);
    // a private chat shows its person's name and picture
    for (auto it = m_chats.cbegin(); it != m_chats.cend(); ++it) {
        const QJsonObject ct = obj(*it, "type"_L1);
        if (type(ct) == "chatTypePrivate"_L1 && num(ct, "user_id"_L1) == id)
            chatChanged(it.key());
    }
    if (id == m_myId)
        for (Sub &s : m_subs)
            if (s.kind == "self"_L1)
                sendSelf(s);
}

void TelegramClient::chatChanged(qint64 chatId)
{
    m_unreadTimer.start();
    refreshChats(chatId);
}

void TelegramClient::recountUnread()
{
    int n = 0;
    for (const QJsonObject &c : std::as_const(m_chats)) {
        if (!inList(c, u"chatListMain"_s))
            continue;
        if (obj(c, "notification_settings"_L1).value("mute_for"_L1).toInt() > 0)
            continue;
        const int u = c.value("unread_count"_L1).toInt();
        n += u > 0 ? u : (c.value("is_marked_as_unread"_L1).toBool() ? 1 : 0);
    }
    if (n != m_unread) {
        m_unread = n;
        Q_EMIT unreadChanged();
    }
}

// --- rows

bool TelegramClient::inList(const QJsonObject &chat, const QString &list, qint64 *order, bool *pinned) const
{
    const QJsonArray positions = chat.value("positions"_L1).toArray();
    for (const QJsonValue &v : positions) {
        const QJsonObject p = v.toObject();
        if (listKey(obj(p, "list"_L1)) != list)
            continue;
        const qint64 o = num(p, "order"_L1);
        if (o == 0)
            return false;
        if (order)
            *order = o;
        if (pinned)
            *pinned = p.value("is_pinned"_L1).toBool();
        return true;
    }
    return false;
}

// a person for the new-chat list
QVariantMap TelegramClient::userResult(qint64 userId)
{
    const QJsonObject user = m_users.value(userId);
    const QString name = (str(user, "first_name"_L1) + u' ' + str(user, "last_name"_L1)).trimmed();
    const QJsonArray names = obj(user, "usernames"_L1).value("active_usernames"_L1).toArray();
    const QString phone = str(user, "phone_number"_L1);
    QString detail;
    if (!names.isEmpty())
        detail = u'@' + names.first().toString();
    else if (!phone.isEmpty())
        detail = u'+' + phone;
    return {{u"kind"_s, u"user"_s}, {u"id"_s, QString::number(userId)}, {u"name"_s, name.isEmpty() ? detail : name},
            {u"detail"_s, detail}, {u"avatar_path"_s, avatarOfUser(userId)},
            {u"bot"_s, type(obj(user, "type"_L1)) == "userTypeBot"_L1}};
}

QString TelegramClient::personName(const QJsonObject &senderId) const
{
    if (type(senderId) == "messageSenderUser"_L1) {
        const QJsonObject u = m_users.value(num(senderId, "user_id"_L1));
        const QString name = (str(u, "first_name"_L1) + u' ' + str(u, "last_name"_L1)).trimmed();
        if (!name.isEmpty())
            return name;
        const QJsonObject un = obj(u, "usernames"_L1);
        const QJsonArray active = un.value("active_usernames"_L1).toArray();
        return active.isEmpty() ? QString() : u"@"_s + active.first().toString();
    }
    return str(m_chats.value(num(senderId, "chat_id"_L1)), "title"_L1);
}

void TelegramClient::fillPerson(const QJsonObject &senderId, v2::Person *p)
{
    if (type(senderId) == "messageSenderUser"_L1) {
        const qint64 uid = num(senderId, "user_id"_L1);
        const QJsonObject u = m_users.value(uid);
        p->set_id(sd(chatKey(uid)));
        p->set_name(sd(personName(senderId)));
        p->set_phone(sd(str(u, "phone_number"_L1)));
        p->set_avatar_path(sd(avatarOfUser(uid)));
        p->set_self(uid == m_myId);
    } else {
        const qint64 cid = num(senderId, "chat_id"_L1);
        p->set_id(sd(chatKey(cid)));
        p->set_name(sd(personName(senderId)));
        if (m_chats.contains(cid))
            p->set_avatar_path(sd(avatarOfChat(m_chats.value(cid))));
    }
}

void TelegramClient::fillChat(const QJsonObject &chat, v2::ChatRow *row)
{
    const qint64 id = num(chat, "id"_L1);
    row->set_id(sd(chatKey(id)));
    row->set_name(sd(str(chat, "title"_L1)));
    const QJsonObject ct = obj(chat, "type"_L1);
    const QString t = type(ct);
    bool channel = false;
    if (t == "chatTypePrivate"_L1 || t == "chatTypeSecret"_L1) {
        row->set_type(v2::CHAT_TYPE_DIRECT);
    } else if (t == "chatTypeSupergroup"_L1 && ct.value("is_channel"_L1).toBool()) {
        row->set_type(v2::CHAT_TYPE_NEWSLETTER);
        channel = true;
    } else {
        row->set_type(v2::CHAT_TYPE_GROUP);
    }
    QString avatar = avatarOfChat(chat);
    if (avatar.isEmpty() && t == "chatTypePrivate"_L1)
        avatar = avatarOfUser(num(ct, "user_id"_L1));
    row->set_avatar_path(sd(avatar));
    const QJsonObject last = obj(chat, "last_message"_L1);
    if (!last.isEmpty()) {
        auto *p = row->mutable_preview();
        QString text = preview(obj(last, "content"_L1));
        const bool fromMe = last.value("is_outgoing"_L1).toBool();
        // in a group, whose it is
        if (!fromMe && row->type() == v2::CHAT_TYPE_GROUP) {
            const QString who = personName(obj(last, "sender_id"_L1)).section(u' ', 0, 0);
            if (!who.isEmpty())
                text = who + u": "_s + text;
        }
        p->set_text(sd(text.left(200)));
        p->set_from_me(fromMe);
        if (fromMe)
            p->set_status(type(obj(last, "sending_state"_L1)) == "messageSendingStateFailed"_L1 ? v2::MESSAGE_STATUS_FAILED
                          : last.contains("sending_state"_L1) ? v2::MESSAGE_STATUS_PENDING
                          : num(last, "id"_L1) <= num(chat, "last_read_outbox_message_id"_L1) ? v2::MESSAGE_STATUS_READ
                                                                                             : v2::MESSAGE_STATUS_SENT);
        row->set_last_ms(num(last, "date"_L1) * 1000);
    }
    row->set_unread(uint(std::max(0, chat.value("unread_count"_L1).toInt())));
    // TDLib fetches older history from the server by itself: nothing to ask a phone for
    row->set_history_exhausted(true);
    row->set_marked_unread(chat.value("is_marked_as_unread"_L1).toBool());
    bool pinned = false;
    inList(chat, u"chatListMain"_s, nullptr, &pinned);
    row->set_pinned(pinned);
    row->set_archived(inList(chat, u"chatListArchive"_s) && !inList(chat, u"chatListMain"_s));
    const int muteFor = obj(chat, "notification_settings"_L1).value("mute_for"_L1).toInt();
    row->set_muted(muteFor > 0);
    if (muteFor > 0 && muteFor < 366 * 24 * 3600)
        row->set_mute_end_ms(QDateTime::currentMSecsSinceEpoch() + qint64(muteFor) * 1000);
    const bool canSend = obj(chat, "permissions"_L1).value("can_send_basic_messages"_L1).toBool();
    // a channel takes posts from its admins only; a group may forbid members
    row->set_read_only(channel ? !canSend : (t != "chatTypePrivate"_L1 && !canSend));
}

void TelegramClient::fullChats(Sub &sub)
{
    const QString list = subList(sub.params);
    const QString filter = sub.params.value(u"filter"_s).toString();
    v2::ViewUpdate u;
    u.set_reset(true);
    sub.shown.clear();
    for (auto it = m_chats.cbegin(); it != m_chats.cend(); ++it) {
        qint64 order = 0;
        if (!inList(*it, list, &order))
            continue;
        auto *up = u.add_changes()->mutable_upsert();
        auto *row = up->mutable_chat();
        fillChat(*it, row);
        if ((filter == "CHAT_FILTER_DIRECT"_L1 && row->type() != v2::CHAT_TYPE_DIRECT)
            || (filter == "CHAT_FILTER_GROUPS"_L1 && row->type() == v2::CHAT_TYPE_DIRECT)) {
            u.mutable_changes()->RemoveLast();
            continue;
        }
        up->set_id(row->id());
        up->set_sort(be64(~quint64(order)));
        sub.shown.insert(it.key());
    }
    if (m_chatsLoaded || !m_chats.isEmpty())
        u.mutable_ready()->set_exhausted(true);
    sub.readySent = m_chatsLoaded;
    emitUpdate(sub, u);
}

void TelegramClient::refreshChats(qint64 chatId)
{
    const auto chatIt = m_chats.constFind(chatId);
    if (chatIt == m_chats.cend())
        return;
    const QJsonObject &chat = chatIt.value();
    for (Sub &sub : m_subs) {
        if (sub.kind == "chat"_L1 && sub.chatId == chatId) {
            v2::ViewUpdate u;
            auto *up = u.add_changes()->mutable_upsert();
            up->set_id(sd(chatKey(chatId)));
            fillChat(chat, up->mutable_chat());
            u.mutable_ready();
            emitUpdate(sub, u);
        } else if (sub.kind == "chats"_L1) {
            const QString filter = sub.params.value(u"filter"_s).toString();
            qint64 order = 0;
            bool in = inList(chat, subList(sub.params), &order);
            v2::ViewUpdate u;
            if (in) {
                auto *up = u.add_changes()->mutable_upsert();
                auto *row = up->mutable_chat();
                fillChat(chat, row);
                if ((filter == "CHAT_FILTER_DIRECT"_L1 && row->type() != v2::CHAT_TYPE_DIRECT)
                    || (filter == "CHAT_FILTER_GROUPS"_L1 && row->type() == v2::CHAT_TYPE_DIRECT)) {
                    u.mutable_changes()->RemoveLast();
                    in = false;
                } else {
                    up->set_id(row->id());
                    up->set_sort(be64(~quint64(order)));
                    sub.shown.insert(chatId);
                }
            }
            if (!in) {
                if (!sub.shown.remove(chatId))
                    continue;
                u.add_changes()->mutable_remove()->set_id(sd(chatKey(chatId)));
            }
            emitUpdate(sub, u);
        }
    }
}

void TelegramClient::sendSelf(Sub &sub)
{
    v2::ViewUpdate u;
    u.set_reset(true);
    if (m_myId) {
        const QJsonObject me = m_users.value(m_myId);
        auto *up = u.add_changes()->mutable_upsert();
        up->set_id(sd(chatKey(m_myId)));
        auto *row = up->mutable_self();
        row->set_id(sd(chatKey(m_myId)));
        row->set_phone(sd(str(me, "phone_number"_L1)));
        row->set_push_name(sd(personName(QJsonObject{{"@type"_L1, u"messageSenderUser"_s}, {"user_id"_L1, m_myId}})));
        row->set_avatar_path(sd(avatarOfUser(m_myId)));
    }
    u.mutable_ready();
    emitUpdate(sub, u);
}
