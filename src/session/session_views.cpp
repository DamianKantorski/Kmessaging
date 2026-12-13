// The views' contents: the chat list, one chat, its messages (paged from
// libsession's database), the account, and the notifications.
#include "session_p.h"

#include <QFileInfo>

using namespace Qt::StringLiterals;
using namespace sess;

void SessionClient::fullChats(Sub &sub)
{
    const QString filter = sub.params.value(u"filter"_s).toString();
    // hidden conversations (the "archive") are not in libsession's lists
    const bool archived = sub.params.value(u"archived"_s).toBool();
    v2::ViewUpdate u;
    u.set_reset(true);
    for (const auto &[id, c] : d->convos) {
        if (archived)
            break;
        if ((filter == "CHAT_FILTER_DIRECT"_L1 && !c.dm()) || (filter == "CHAT_FILTER_GROUPS"_L1 && c.dm()))
            continue;
        auto *up = u.add_changes()->mutable_upsert();
        auto *row = up->mutable_chat();
        fillChat(c, row);
        up->set_id(row->id());
        // newest first
        up->set_sort(be64(~quint64(row->last_ms())));
    }
    u.mutable_ready()->set_exhausted(true);
    emitUpdate(sub, u);
}

void SessionClient::sendChat(Sub &sub)
{
    const sc::AnyConversation *c = d->convo(sub.chat);
    if (!c)
        return;
    v2::ViewUpdate u;
    auto *up = u.add_changes()->mutable_upsert();
    up->set_id(sd(chatKey(sub.chat)));
    fillChat(*c, up->mutable_chat());
    u.mutable_ready();
    emitUpdate(sub, u);
}

void SessionClient::sendSelf(Sub &sub)
{
    v2::ViewUpdate u;
    u.set_reset(true);
    if (m_ready) {
        auto *up = u.add_changes()->mutable_upsert();
        up->set_id(sd(chatKey(m_sessionId)));
        auto *row = up->mutable_self();
        row->set_id(sd(chatKey(m_sessionId)));
        row->set_push_name(sd(m_displayName.isEmpty() ? shortId(m_sessionId) : m_displayName));
        row->set_avatar_path(sd(pictureOf(m_sessionId)));
    }
    u.mutable_ready();
    emitUpdate(sub, u);
}

// one message, new or changed, to a view of its chat
void SessionClient::sendMessage(Sub &sub, const sc::Message &m)
{
    v2::ViewUpdate u;
    auto *up = u.add_changes()->mutable_upsert();
    up->set_id(sd(messageKey(m)));
    up->set_sort(sortKey(m));
    fillMessage(m, up->mutable_message());
    emitUpdate(sub, u);
}

// A page of a chat's history: the newest (the view's start, a reset), or
// the one before the oldest shown (older).
void SessionClient::fetchHistory(quint64 subId, int limit, bool older)
{
    auto it = m_subs.find(subId);
    if (it == m_subs.end() || !d->client)
        return;
    std::optional<sc::MessageCursor> before;
    if (older && it->oldestId)
        before = sc::MessageCursor{session::sys_ms{std::chrono::milliseconds{it->oldestMs}}, it->oldestId};
    it->loading = true;

    auto page = [this, subId, limit, older](session::Expected<std::vector<sc::Message>> msgs) {
        auto it = m_subs.find(subId);
        if (it == m_subs.end())
            return;
        Sub &s = *it;
        s.loading = false;
        v2::ViewUpdate u;
        u.set_reset(!older);
        if (msgs) {
            for (const sc::Message &m : *msgs) {
                auto *up = u.add_changes()->mutable_upsert();
                up->set_id(sd(messageKey(m)));
                up->set_sort(sortKey(m));
                fillMessage(m, up->mutable_message());
                // history is not news
                m_notified.insert(m.id);
                // pictures fetched as they come into view
                if (!m.attachments.empty() && fetchedItself(m, d->filePath(m.id, m.attachments.front())))
                    fetchFile(m.id, 0, nullptr);
                else
                    ensureDisplayCopy(m);
            }
            // newest first: the last is the oldest
            if (!msgs->empty()) {
                s.oldestMs = msOf(msgs->back().timestamp);
                s.oldestId = msgs->back().id;
            }
            s.exhausted = int(msgs->size()) < limit;
        } else {
            s.exhausted = true;
        }
        u.mutable_ready()->set_exhausted(s.exhausted);
        emitUpdate(s, u);
    };

    d->client->conversation(sc::ConversationId::parse(sd(it->chat)),
                            [this, subId, limit, older, before, page](
                                session::Expected<std::optional<sc::AnyConversation>> c) {
        auto it = m_subs.find(subId);
        if (it == m_subs.end())
            return;
        if (!c || !*c) {
            it->loading = false;
            if (older) {
                v2::ViewUpdate u;
                u.mutable_ready()->set_exhausted(true);
                emitUpdate(*it, u);
            } else if (it->view) {
                it->view->subscribeFailed(u"ERROR_CODE_NOT_FOUND"_s, tr("No such chat"));
            }
            return;
        }
        (*c)->messages(limit, before, page);
    });
}

void SessionClient::notify(const sc::Message &m)
{
    const QString convo = qs(m.conversation.to_string());
    const sc::AnyConversation *c = d->convo(convo);
    if (c && isMuted(*c))
        return;
    v2::MessageRow row;
    fillMessage(m, &row);
    for (Sub &sub : m_subs) {
        if (sub.kind != "notifications"_L1)
            continue;
        v2::ViewUpdate u;
        auto *up = u.add_changes()->mutable_upsert();
        up->set_id(sd(chatKey(convo)));
        auto *n = up->mutable_notification();
        n->set_id(sd(chatKey(convo)));
        n->set_chat_id(sd(chatKey(convo)));
        n->set_message_id(row.id());
        n->set_title(sd(d->convoName(convo)));
        n->set_body(row.text().empty() ? std::string(row.fallback()) : std::string(row.text()));
        *n->mutable_sender() = row.sender();
        n->set_avatar_path(row.sender().avatar_path());
        n->set_count(uint(std::max(1, c ? c->unread() : 1)));
        n->set_t_ms(row.t_ms());
        n->set_sound(true);
        emitUpdate(sub, u);
    }
}
