// What libsession reports, on our thread (its dispatcher): conversations
// coming, changing and going, messages added and updated. Each change goes
// to the views that show it.
#include "session_p.h"

#include <QDateTime>

using namespace Qt::StringLiterals;
using namespace sess;

sc::callbacks SessionClient::makeCallbacks()
{
    sc::callbacks cbs;
    cbs.conversation_added = [this](sc::AnyConversation &&c) { putConversation(std::move(c)); };
    cbs.conversation_updated = [this](sc::AnyConversation &&c) { putConversation(std::move(c)); };
    cbs.conversation_removed = [this](sc::ConversationId &&id) { dropConversation(qs(id.to_string())); };
    cbs.conversation_list_replaced = [this](std::vector<sc::AnyConversation> &&list) {
        replaceConversations(std::move(list), false);
    };
    cbs.request_list_replaced = [this](std::vector<sc::AnyConversation> &&list) {
        replaceConversations(std::move(list), true);
    };
    cbs.messages_added = [this](std::vector<sc::Message> &&msgs) { putMessages(msgs, true); };
    cbs.messages_updated = [this](std::vector<sc::Message> &&msgs) { putMessages(msgs, false); };
    cbs.history_replaced = [this](sc::ConversationId &&id) { historyReplaced(qs(id.to_string())); };
    return cbs;
}

void SessionClient::putConversation(sc::AnyConversation &&c)
{
    const QString id = qs(c.id().to_string());
    d->convos.insert_or_assign(id, std::move(c));
    for (Sub &s : m_subs) {
        if (s.kind == "chats"_L1 && m_chatsLoaded)
            fullChats(s);
        else if (s.kind == "chat"_L1 && s.chat == id)
            sendChat(s);
    }
    recountUnread();
}

void SessionClient::dropConversation(const QString &convo)
{
    d->convos.erase(convo);
    chatsChanged();
}

void SessionClient::replaceConversations(std::vector<sc::AnyConversation> &&list, bool requests)
{
    // the other list stays: requests and conversations are disjoint
    for (auto it = d->convos.begin(); it != d->convos.end();) {
        const sc::DM *dm = it->second.dm();
        const bool isRequest = dm && dm->request;
        if (isRequest == requests)
            it = d->convos.erase(it);
        else
            ++it;
    }
    for (auto &c : list) {
        const QString id = qs(c.id().to_string());
        d->convos.insert_or_assign(id, std::move(c));
    }
    chatsChanged();
}

void SessionClient::putMessages(const std::vector<sc::Message> &msgs, bool added)
{
    const qint64 recent = QDateTime::currentMSecsSinceEpoch() - 5 * 60 * 1000;
    for (const sc::Message &m : msgs) {
        const QString convo = qs(m.conversation.to_string());
        bool shown = false;
        for (Sub &s : m_subs)
            if (s.kind == "messages"_L1 && s.chat == convo) {
                sendMessage(s, m);
                shown = true;
            }
        // what comes in while its chat is open: its picture fetched too,
        // as for the history (it used to wait for a click)
        if (shown && !m.attachments.empty() && fetchedItself(m, d->filePath(m.id, m.attachments.front())))
            fetchFile(m.id, 0, nullptr);
        else if (shown)
            ensureDisplayCopy(m);
        // a popup for what has just come in
        if (added && !m.outgoing && !m.deleted && !m_notified.contains(m.id) && msOf(m.timestamp) > recent) {
            m_notified.insert(m.id);
            notify(m);
        }
    }
}

void SessionClient::historyReplaced(const QString &convo)
{
    for (Sub &s : m_subs)
        if (s.kind == "messages"_L1 && s.chat == convo)
            fetchHistory(s.id, int(s.limit), false);
}

// the whole list again, to every view of it
void SessionClient::chatsChanged()
{
    for (Sub &s : m_subs)
        if (s.kind == "chats"_L1 && m_chatsLoaded)
            fullChats(s);
    recountUnread();
}

void SessionClient::recountUnread()
{
    int n = 0;
    for (const auto &[id, c] : d->convos)
        if (!isMuted(c))
            n += c.unread() + (c.marked_unread() && c.unread() == 0 ? 1 : 0);
    if (n != m_unread) {
        m_unread = n;
        Q_EMIT unreadChanged();
    }
}
