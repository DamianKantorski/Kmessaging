#include "telegram_p.h"

void TelegramClient::emitUpdate(Sub &sub, v2::ViewUpdate &u)
{
    if (!sub.view)
        return;
    u.set_sub(sub.id);
    sub.view->applyUpdate(u);
}

quint64 TelegramClient::subscribe(View *view, const QString &viewName, const QVariantMap &params, uint limit)
{
    const quint64 id = m_nextSub++;
    Sub sub;
    sub.id = id;
    sub.view = view;
    sub.kind = viewName;
    sub.params = params;
    sub.limit = limit ? limit : 60;
    sub.chatId = parseChatId(params.value(u"chat_id"_s).toString());
    m_subs.insert(id, sub);
    view->subscribed(id, {});
    // the first rows after this call returns, as a daemon would send them
    QTimer::singleShot(0, this, [this, id] {
        auto it = m_subs.find(id);
        if (it == m_subs.end())
            return;
        Sub &s = *it;
        if (s.kind == "chats"_L1) {
            fullChats(s);
        } else if (s.kind == "chat"_L1) {
            if (m_chats.contains(s.chatId)) {
                refreshChats(s.chatId);
            } else {
                send(QJsonObject{{"@type"_L1, u"getChat"_s}, {"chat_id"_L1, s.chatId}}, [this, id](const QJsonObject &r) {
                    auto it = m_subs.find(id);
                    if (it == m_subs.end())
                        return;
                    if (type(r) == "error"_L1) {
                        if (it->view)
                            it->view->subscribeFailed(u"ERROR_CODE_NOT_FOUND"_s, str(r, "message"_L1));
                        return;
                    }
                    putChat(r);
                });
            }
        } else if (s.kind == "messages"_L1) {
            send(QJsonObject{{"@type"_L1, u"openChat"_s}, {"chat_id"_L1, s.chatId}});
            fetchHistory(id, 0, int(s.limit));
        } else if (s.kind == "self"_L1) {
            sendSelf(s);
        } else if (s.kind == "typing"_L1) {
            v2::ViewUpdate u;
            u.set_reset(true);
            u.mutable_ready();
            emitUpdate(s, u);
            for (auto t = m_typing.cbegin(); t != m_typing.cend(); ++t)
                sendTyping(t.key());
        } else {
            // notifications, and views Telegram has nothing for (presence, ...)
            v2::ViewUpdate u;
            u.set_reset(true);
            u.mutable_ready();
            emitUpdate(s, u);
        }
    });
    return id;
}

void TelegramClient::unsubscribe(quint64 sub)
{
    const Sub s = m_subs.take(sub);
    if (s.kind == "messages"_L1) {
        bool other = false;
        for (const Sub &o : std::as_const(m_subs))
            other = other || (o.kind == "messages"_L1 && o.chatId == s.chatId);
        if (!other)
            send(QJsonObject{{"@type"_L1, u"closeChat"_s}, {"chat_id"_L1, s.chatId}});
    }
}

void TelegramClient::extend(quint64 sub, uint count, bool older)
{
    auto it = m_subs.find(sub);
    if (it == m_subs.end())
        return;
    if (it->kind != "messages"_L1 || !older || it->exhausted || it->messages.isEmpty()) {
        v2::ViewUpdate u;
        u.mutable_ready()->set_exhausted(it->exhausted || it->kind != "messages"_L1);
        emitUpdate(*it, u);
        return;
    }
    fetchHistory(sub, it->messages.firstKey(), int(count));
}
