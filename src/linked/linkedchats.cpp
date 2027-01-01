#include "linkedchats.h"

#include "chatfilter.h"

#include "accountdirs.h"
#include "pbconvert.h"
#include "view.h"

#include "whatevr/v2/frame.pb.h"

#include <QJSEngine>
#include <QLoggingCategory>
#include <QTimer>

#include <algorithm>
#include <functional>

Q_LOGGING_CATEGORY(lcLinked, "kmessaging.linked", QtInfoMsg)

namespace v2 = whatevr::v2;
using namespace Qt::StringLiterals;

namespace
{
LinkedChats *s_instance = nullptr;

// a network that doesn't answer (Telegram without the internet) is waited
// for this long, then the others are shown
constexpr int kPatienceMs = 2500;

QVariantMap errorMap(const QString &message, const QString &code)
{
    return {{u"code"_s, code}, {u"message"_s, message}};
}

std::string be64(quint64 v)
{
    std::string b(8, '\0');
    for (int i = 0; i < 8; ++i)
        b[size_t(i)] = char((v >> (56 - 8 * i)) & 0xff);
    return b;
}
}

namespace linked
{
// one member's view, made here instead of in QML; each change goes on to
// `changed` too, as it came
class MemberView : public View
{
public:
    using View::View;

    // it had nothing older, when last told
    bool ended = false;

    void open(const QString &viewName, const QString &chat, int limit)
    {
        classBegin();
        setLimit(limit);
        setView(viewName);
        setParams({{u"chat_id"_s, chat}});
        componentComplete();
    }
    bool up() const
    {
        const Service *s = source();
        return s && reachable(s);
    }
    void applyUpdate(const v2::ViewUpdate &u) override
    {
        View::applyUpdate(u);
        if (changed)
            changed(u);
    }

    std::function<void(const v2::ViewUpdate &)> changed;

protected:
    bool reachable(const Service *s) const override
    {
        // (presence and such only from an account that is there)
        return view() == "messages"_L1 ? s->keepsHistory() : s->isConnected();
    }
};
}

using linked::Group;
using linked::Member;
using linked::MemberView;

struct LinkedChats::Sub {
    quint64 id = 0;
    QPointer<View> view;
    QString kind;
    QVariantMap params;
    QString group;
    int limit = 60;

    // messages (and presence): the members' views, as in the group
    std::vector<std::unique_ptr<MemberView>> members;
    linked::Merge merge;
    QHash<QString, std::string> rows;    // id -> MessageRow, serialized
    QSet<QString> dirty;                 // changed since the last update
    QHash<QString, QByteArray> sent;     // id -> its place, what the view has
    int wanted = 60;
    int empties = 0;                     // pages that brought nothing, in a row
    int before = 0;                      // rows of the source when its page was asked for
    bool asked = false;                  // the view waits for "ready"
    bool patient = true;
    bool queued = false;
};

// a search in every member, merged page by page
struct LinkedChats::Search {
    struct Part {
        QString chat;
        QVariantList hits;   // newest first, not shown yet
        QString last;        // where its next page starts
        bool more = true;
    };
    QString group;
    QString query;
    int limit = 50;
    QList<Part> parts;
    QString lastShown;
    int waiting = 0;
    Reply reply;
};

// ---------------------------------------------------------------- the groups

LinkedChats::LinkedChats(QObject *parent)
    : Service(parent)
    , m_file(accountdirs::data() + u"/linked.json"_s)
    , m_groups(linked::load(m_file))
{
    s_instance = this;
    // (the other services are made in the same breath)
    QTimer::singleShot(0, this, &LinkedChats::watch);
}

LinkedChats::~LinkedChats()
{
    s_instance = nullptr;
}

LinkedChats *LinkedChats::instance()
{
    return s_instance;
}

LinkedChats *LinkedChats::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

Group *LinkedChats::find(const QString &id)
{
    const auto it = std::find_if(m_groups.begin(), m_groups.end(), [&](const Group &g) { return g.id == id; });
    return it == m_groups.end() ? nullptr : &*it;
}

const Group *LinkedChats::find(const QString &id) const
{
    return const_cast<LinkedChats *>(this)->find(id);
}

void LinkedChats::store()
{
    if (!linked::save(m_file, m_groups))
        qCWarning(lcLinked) << "could not save" << m_file;
}

QVariantMap LinkedChats::group(const QString &id) const
{
    const Group *g = find(id);
    if (!g)
        return {};
    QVariantList members;
    for (const Member &m : g->members) {
        const QString service = nameForId(m.chat);
        const Service *s = byName(service);
        const MemberView *v = m_chats.value(m.chat);
        const QVariantMap chat = v ? v->object() : QVariantMap();
        members << QVariantMap{{u"chat"_s, m.chat},
                               {u"name"_s, chat.value(u"name"_s, m.name)},
                               {u"service"_s, service},
                               {u"avatar"_s, chat.value(u"avatar_path"_s).toString()},
                               {u"here"_s, s && s->isConnected() && !chat.isEmpty() && !chat.value(u"read_only"_s).toBool()}};
    }
    return {{u"id"_s, g->id}, {u"name"_s, g->name}, {u"target"_s, targetOf(id)}, {u"members"_s, members}};
}

QVariantList LinkedChats::groups() const
{
    QVariantList out;
    for (const Group &g : m_groups)
        out << group(g.id);
    return out;
}

int LinkedChats::unread() const
{
    int n = 0;
    for (const Group &g : m_groups) {
        for (const Member &m : g.members) {
            const MemberView *v = m_chats.value(m.chat);
            n += v ? v->unreadTotal() : 0;
        }
    }
    return n;
}

QString LinkedChats::save(const QString &id, const QString &name, const QStringList &chats)
{
    if (chats.size() < 2)
        return {};
    Group g;
    const Group *old = find(id);
    if (old)
        g = *old;
    else
        g.id = linked::newId();
    g.name = name.trimmed();
    const QList<Member> before = g.members;
    g.members.clear();
    for (const QString &c : chats) {
        const auto was = std::find_if(before.cbegin(), before.cend(), [&](const Member &m) { return m.chat == c; });
        g.members << (was == before.cend() ? Member{c, {}} : *was);
    }
    if (!chats.contains(g.target))
        g.target.clear();
    const bool reopen = old && g.members != before;
    if (Group *there = find(g.id))
        *there = g;
    else
        m_groups << g;
    store();
    watch();
    if (reopen) {
        for (const auto &s : m_subs) {
            if (s->group == g.id && s->kind == "messages"_L1)
                openMessages(*s);
            else if (s->group == g.id && s->kind == "presence"_L1)
                openPresence(*s);
        }
    }
    chatChanged();
    return g.id;
}

void LinkedChats::remove(const QString &id)
{
    if (!m_groups.removeIf([&](const Group &g) { return g.id == id; }))
        return;
    store();
    for (const auto &s : m_subs) {
        if (s->kind == "chats"_L1) {
            v2::ViewUpdate u;
            u.add_changes()->mutable_remove()->set_id(id.toStdString());
            emitUpdate(*s, u);
        }
    }
    watch();
    chatChanged();
}

QString LinkedChats::targetOf(const QString &id) const
{
    const Group *g = find(id);
    if (!g)
        return {};
    QString newest;
    qint64 at = -1;
    for (const Member &m : g->members) {
        const MemberView *v = m_chats.value(m.chat);
        const QVariantMap chat = v ? v->object() : QVariantMap();
        if (chat.isEmpty() || !v->up() || chat.value(u"read_only"_s).toBool())
            continue;
        if (m.chat == g->target)
            return m.chat;
        const qint64 ms = chat.value(u"last_ms"_s).toLongLong();
        if (ms > at) {
            at = ms;
            newest = m.chat;
        }
    }
    return newest;
}

void LinkedChats::setTarget(const QString &id, const QString &chat)
{
    Group *g = find(id);
    if (!g || g->target == chat)
        return;
    g->target = chat;
    store();
    Q_EMIT groupsChanged();
}

QVariantMap LinkedChats::typingIn(const QVariantMap &typing) const
{
    QVariantMap out;
    for (const Group &g : m_groups) {
        for (const Member &m : g.members) {
            const QVariantMap row = typing.value(m.chat).toMap();
            if (!row.value(u"typists"_s).toList().isEmpty()) {
                out.insert(g.id, row);
                break;
            }
        }
    }
    return out;
}

void LinkedChats::watch()
{
    QSet<QString> needed;
    for (const Group &g : std::as_const(m_groups))
        for (const Member &m : g.members)
            needed.insert(m.chat);
    for (auto it = m_chats.begin(); it != m_chats.end();) {
        if (needed.contains(it.key())) {
            ++it;
            continue;
        }
        it.value()->deleteLater();
        it = m_chats.erase(it);
    }
    for (const QString &chat : std::as_const(needed)) {
        if (m_chats.contains(chat))
            continue;
        auto *v = new MemberView(this);
        m_chats.insert(chat, v);
        connect(v, &View::objectChanged, this, &LinkedChats::chatChanged);
        connect(v, &View::readyChanged, this, &LinkedChats::chatChanged);
        v->open(u"chat"_s, chat, 1);
    }
}

// once for all that changed together
void LinkedChats::chatChanged()
{
    if (m_changeQueued)
        return;
    m_changeQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_changeQueued = false;
        bool renamed = false;
        for (Group &g : m_groups) {
            for (Member &m : g.members) {
                const MemberView *v = m_chats.value(m.chat);
                const QString now = v ? v->object().value(u"name"_s).toString() : QString();
                if (!now.isEmpty() && now != m.name) {
                    m.name = now;
                    renamed = true;
                }
            }
        }
        if (renamed)
            store();
        for (const auto &s : m_subs) {
            if (s->kind == "chats"_L1)
                sendChats(*s);
            else if (s->kind == "chat"_L1)
                sendChat(*s);
        }
        Q_EMIT groupsChanged();
    });
}

// ---------------------------------------------------------------- the chat rows

void LinkedChats::fillChat(const Group &g, v2::ChatRow *row) const
{
    row->set_id(g.id.toStdString());
    row->set_type(v2::CHAT_TYPE_DIRECT);
    row->set_pinned(g.pinned);
    bool muted = true, exhausted = true;
    // blocked: on every network that can (they are one person)
    bool blocked = true, blockable = false;
    uint unread = 0;
    QString firstName;
    for (const Member &m : g.members) {
        const MemberView *v = m_chats.value(m.chat);
        const QVariantMap c = v ? v->object() : QVariantMap();
        if (firstName.isEmpty())
            firstName = c.value(u"name"_s, m.name).toString();
        if (c.isEmpty())
            continue;
        if (c.value(u"type"_s).toString() != "CHAT_TYPE_DIRECT"_L1)
            row->set_type(v2::CHAT_TYPE_GROUP);
        if (row->avatar_path().empty())
            row->set_avatar_path(c.value(u"avatar_path"_s).toString().toStdString());
        const qint64 ms = c.value(u"last_ms"_s).toLongLong();
        if (ms > row->last_ms()) {
            row->set_last_ms(ms);
            QString error;
            QVariantMap preview = c.value(u"preview"_s).toMap();
            if (preview.isEmpty() || !pb::fromVariant(preview, row->mutable_preview(), &error))
                row->clear_preview();
        }
        unread += c.value(u"unread"_s).toUInt();
        if (c.value(u"marked_unread"_s).toBool())
            row->set_marked_unread(true);
        if (c.value(u"loading_older"_s).toBool())
            row->set_loading_older(true);
        if (c.value(u"blockable"_s).toBool()) {
            blockable = true;
            blocked = blocked && c.value(u"blocked"_s).toBool();
        }
        muted = muted && c.value(u"muted"_s).toBool();
        exhausted = exhausted && c.value(u"history_exhausted"_s).toBool();
    }
    row->set_name((g.name.isEmpty() ? firstName : g.name).toStdString());
    row->set_unread(unread);
    row->set_muted(muted);
    row->set_blockable(blockable);
    row->set_blocked(blockable && blocked);
    row->set_history_exhausted(exhausted);
}

bool LinkedChats::wanted(const v2::ChatRow &row, const QVariantMap &params)
{
    const QString filter = params.value(u"filter"_s).toString();
    return !params.value(u"archived"_s).toBool()
        && chatPasses(filter, row);
}

void LinkedChats::sendChats(Sub &sub)
{
    v2::ViewUpdate u;
    for (const Group &g : std::as_const(m_groups)) {
        v2::ChatRow row;
        fillChat(g, &row);
        if (!wanted(row, sub.params))
            continue;
        auto *up = u.add_changes()->mutable_upsert();
        up->set_id(row.id());
        // the pinned first, then by the newest message
        up->set_sort(std::string(1, row.pinned() ? '\0' : '\1') + be64(~quint64(row.last_ms())));
        *up->mutable_chat() = row;
    }
    u.mutable_ready()->set_exhausted(true);
    emitUpdate(sub, u);
}

void LinkedChats::sendChat(Sub &sub)
{
    const Group *g = find(sub.group);
    if (!g) {
        if (sub.view)
            sub.view->subscribeFailed(u"ERROR_CODE_NOT_FOUND"_s, tr("No such chat"));
        return;
    }
    v2::ViewUpdate u;
    auto *up = u.add_changes()->mutable_upsert();
    up->set_id(g->id.toStdString());
    fillChat(*g, up->mutable_chat());
    u.mutable_ready();
    emitUpdate(sub, u);
}

// ---------------------------------------------------------------- the views

void LinkedChats::emitUpdate(Sub &sub, v2::ViewUpdate &u)
{
    if (!sub.view)
        return;
    u.set_sub(sub.id);
    sub.view->applyUpdate(u);
}

quint64 LinkedChats::subscribe(View *view, const QString &viewName, const QVariantMap &params, uint limit)
{
    auto sub = std::make_unique<Sub>();
    const quint64 id = sub->id = m_nextSub++;
    sub->view = view;
    sub->kind = viewName;
    sub->params = params;
    sub->group = params.value(u"chat_id"_s).toString();
    sub->limit = sub->wanted = limit ? int(limit) : 60;
    m_subs.push_back(std::move(sub));
    view->subscribed(id, {});
    QTimer::singleShot(0, this, [this, id] {
        const auto it = std::find_if(m_subs.begin(), m_subs.end(), [&](const auto &s) { return s->id == id; });
        if (it == m_subs.end())
            return;
        Sub &s = **it;
        if (s.kind == "chats"_L1) {
            sendChats(s);
        } else if (s.kind == "chat"_L1) {
            sendChat(s);
        } else if (s.kind == "messages"_L1) {
            openMessages(s);
        } else if (s.kind == "presence"_L1) {
            openPresence(s);
        } else {
            v2::ViewUpdate u;
            u.set_reset(true);
            u.mutable_ready()->set_exhausted(true);
            emitUpdate(s, u);
        }
    });
    return id;
}

void LinkedChats::unsubscribe(quint64 sub)
{
    std::erase_if(m_subs, [&](const auto &s) { return s->id == sub; });
}

void LinkedChats::openMessages(Sub &sub)
{
    const Group *g = find(sub.group);
    if (!g)
        return;
    sub.members.clear();
    sub.merge = linked::Merge(int(g->members.size()));
    sub.rows.clear();
    sub.dirty.clear();
    sub.wanted = sub.limit;
    sub.empties = 0;
    sub.asked = true;
    sub.patient = true;
    const quint64 id = sub.id;
    Sub *s = &sub; // (kept by its own members: they go with it)
    for (int i = 0; i < g->members.size(); ++i) {
        auto v = std::make_unique<MemberView>();
        MemberView *view = v.get();
        const auto state = [this, s, view, i] {
            // one that can't be read now holds nobody back
            const bool more = view->up() && !(view->ready() && view->exhausted());
            if (view->ready() && view->exhausted()) {
                view->ended = true;
            } else if (view->ready() && more && view->ended) {
                // its network was asked for older ones and gave them: a page
                // of them at once, or the others' old rows would wait for it
                view->ended = false;
                s->wanted = std::max(s->wanted, int(s->sent.size()) + 50);
                s->empties = 0;
                s->before = -1;
                s->asked = true;
            }
            s->merge.setState(i, view->ready() || (!s->patient && !view->extending()), more && (view->ready() || s->patient));
            pumpLater(*s);
        };
        view->changed = [s, view, i, state](const v2::ViewUpdate &u) {
            for (const auto &c : u.changes()) {
                if (c.has_upsert() && c.upsert().has_message()) {
                    const auto &up = c.upsert();
                    const QString row = pb::qstr(up.id());
                    s->rows.insert(row, up.message().SerializeAsString());
                    s->dirty.insert(row);
                    s->merge.put(i, row, up.message().t_ms(), QByteArray(up.sort().data(), qsizetype(up.sort().size())));
                } else if (c.has_remove()) {
                    const QString row = pb::qstr(c.remove().id());
                    s->merge.remove(i, row);
                    s->rows.remove(row);
                }
            }
            // begun again (the network was away): what its window lost
            if (u.reset() || u.has_ready()) {
                for (const QString &row : s->merge.idsOf(i)) {
                    if (view->indexOf(row) < 0) {
                        s->merge.remove(i, row);
                        s->rows.remove(row);
                    }
                }
            }
            state();
        };
        connect(view, &View::readyChanged, this, state);
        connect(view, &View::failed, this, [this, s, i](const QString &code) {
            // the chat is gone from its network
            qCInfo(lcLinked) << "a linked chat can't be read:" << code;
            s->merge.setState(i, true, false);
            pumpLater(*s);
        });
        sub.members.push_back(std::move(v));
        view->open(u"messages"_s, g->members.at(i).chat, sub.limit);
        state();
    }
    QTimer::singleShot(kPatienceMs, this, [this, id] {
        const auto it = std::find_if(m_subs.begin(), m_subs.end(), [&](const auto &x) { return x->id == id; });
        if (it == m_subs.end() || !(*it)->patient)
            return;
        Sub &s = **it;
        s.patient = false;
        for (int i = 0; i < int(s.members.size()); ++i) {
            if (!s.members[size_t(i)]->ready())
                s.merge.setState(i, true, false);
        }
        pumpLater(s);
    });
}

void LinkedChats::pumpLater(Sub &sub)
{
    if (sub.queued)
        return;
    sub.queued = true;
    const quint64 id = sub.id;
    QTimer::singleShot(0, this, [this, id] { pump(id); });
}

void LinkedChats::pump(quint64 id)
{
    const auto it = std::find_if(m_subs.begin(), m_subs.end(), [&](const auto &s) { return s->id == id; });
    if (it == m_subs.end())
        return;
    Sub &s = **it;
    s.queued = false;
    if (!s.merge.ready())
        return;
    const QHash<QString, QByteArray> now = s.merge.visible();
    bool more = false;
    if (s.asked && now.size() < s.wanted) {
        // the source that holds the others back, one page more
        const int i = s.merge.behind();
        if (i >= 0) {
            MemberView &v = *s.members[size_t(i)];
            if (v.extending())
                return;
            s.empties = v.count() > s.before ? 0 : s.empties + 1;
            s.before = v.count();
            if (s.empties < 4) {
                v.extendOlder(std::clamp(s.wanted - int(now.size()), 50, 200));
                more = v.extending();
                // what is on show stays until that page is here
                if (more && now.size() < s.sent.size())
                    return;
            }
        }
    }

    v2::ViewUpdate u;
    for (auto r = now.cbegin(); r != now.cend(); ++r) {
        const auto had = s.sent.constFind(r.key());
        if (had != s.sent.cend() && *had == *r && !s.dirty.contains(r.key()))
            continue;
        auto *up = u.add_changes()->mutable_upsert();
        up->set_id(r.key().toStdString());
        up->set_sort(r->toStdString());
        if (!up->mutable_message()->ParseFromString(s.rows.value(r.key())))
            qCWarning(lcLinked) << "a message could not be read back";
    }
    for (auto r = s.sent.cbegin(); r != s.sent.cend(); ++r) {
        if (!now.contains(r.key()))
            u.add_changes()->mutable_remove()->set_id(r.key().toStdString());
    }
    // (what waits behind the edge comes whole when it is shown)
    s.dirty.clear();
    s.sent = now;
    if (!more && (s.asked || u.changes_size() > 0)) {
        s.asked = false;
        s.empties = 0;
        s.before = 0;
        u.mutable_ready()->set_exhausted(s.merge.exhausted());
    }
    if (u.changes_size() > 0 || u.has_ready())
        emitUpdate(s, u);
}

void LinkedChats::extend(quint64 sub, uint count, bool older)
{
    const auto it = std::find_if(m_subs.begin(), m_subs.end(), [&](const auto &s) { return s->id == sub; });
    if (it == m_subs.end())
        return;
    Sub &s = **it;
    if (s.kind != "messages"_L1 || !older) {
        v2::ViewUpdate u;
        u.mutable_ready()->set_exhausted(true);
        emitUpdate(s, u);
        return;
    }
    s.wanted = int(s.sent.size()) + int(count);
    s.empties = 0;
    s.before = -1;
    s.asked = true;
    pumpLater(s);
}

void LinkedChats::openPresence(Sub &sub)
{
    const Group *g = find(sub.group);
    if (!g)
        return;
    sub.members.clear();
    Sub *s = &sub;
    for (const Member &m : g->members) {
        auto v = std::make_unique<MemberView>();
        v->changed = [this, s](const v2::ViewUpdate &) {
            // the rows of all of them, as they are now
            v2::ViewUpdate all;
            all.set_reset(true);
            int n = 0;
            for (const auto &one : s->members) {
                for (int r = 0; r < one->count(); ++r) {
                    auto *up = all.add_changes()->mutable_upsert();
                    const std::string key = std::to_string(n++);
                    up->set_id(key);
                    up->set_sort(key);
                    QString error;
                    if (!pb::fromVariant(one->get(r), up->mutable_presence(), &error))
                        all.mutable_changes()->RemoveLast();
                }
            }
            all.mutable_ready()->set_exhausted(true);
            emitUpdate(*s, all);
        };
        MemberView *view = v.get();
        sub.members.push_back(std::move(v));
        view->open(u"presence"_s, m.chat, 0);
    }
}

// ---------------------------------------------------------------- the methods

double LinkedChats::call(const QString &method, const QVariantMap &params, const QJSValue &callback)
{
    Reply reply;
    if (callback.isCallable()) {
        reply = [callback, engine = QPointer<QJSEngine>(qjsEngine(this))](const QVariantMap &result, const QVariantMap &error) mutable {
            if (!engine)
                return;
            callback.call({error.isEmpty() ? engine->toScriptValue(result) : QJSValue(QJSValue::NullValue),
                           error.isEmpty() ? QJSValue(QJSValue::NullValue) : engine->toScriptValue(error)});
        };
    }
    call(method, params, reply);
    return 0;
}

void LinkedChats::call(const QString &method, const QVariantMap &params, Reply reply)
{
    const auto done = [&reply](const QVariantMap &result = {}) {
        if (reply)
            reply(result, {});
    };
    const auto failed = [&reply](const QString &message, const QString &code) {
        if (reply)
            reply({}, errorMap(message, code));
    };

    if (method == "search_chats"_L1) {
        const QString query = params.value(u"query"_s).toString().trimmed();
        QVariantList chats;
        for (const Group &g : std::as_const(m_groups)) {
            v2::ChatRow row;
            fillChat(g, &row);
            const bool hit = pb::qstr(row.name()).contains(query, Qt::CaseInsensitive)
                || std::any_of(g.members.cbegin(), g.members.cend(), [&](const Member &m) { return m.name.contains(query, Qt::CaseInsensitive); });
            if (hit)
                chats << pb::toVariant(row);
        }
        done({{u"chats"_s, chats}});
        return;
    }

    Group *g = find(params.value(u"chat_id"_s).toString());
    if (!g) {
        failed(tr("No such chat"), u"ERROR_CODE_NOT_FOUND"_s);
        return;
    }
    if (method == "chat_mark_read"_L1) {
        markRead(*g, params);
        done();
    } else if (method == "search_messages"_L1) {
        search(*g, params, reply);
    } else if (method == "chat_pin"_L1) {
        g->pinned = params.value(u"pinned"_s).toBool();
        store();
        chatChanged();
        done();
    } else if (method == "chat_block"_L1) {
        Group people = *g;
        people.members.removeIf([this](const Member &m) {
            const MemberView *v = m_chats.value(m.chat);
            return !v || !v->object().value(u"blockable"_s).toBool();
        });
        if (people.members.isEmpty())
            failed(tr("A linked chat can't do that"), u"ERROR_CODE_UNIMPLEMENTED"_s);
        else
            passToAll(people, method, params, reply);
    } else if (method == "chat_mute"_L1 || method == "chat_request_older"_L1) {
        passToAll(*g, method, params, reply);
    } else if (method == "send_text"_L1 || method == "send_media"_L1 || method == "send_album"_L1 || method == "chat_typing"_L1) {
        const QString target = targetOf(g->id);
        Service *s = target.isEmpty() ? nullptr : byName(nameForId(target));
        if (!s) {
            failed(tr("None of this group's networks can be written to now"), u"ERROR_CODE_UNAVAILABLE"_s);
            return;
        }
        QVariantMap p = params;
        p[u"chat_id"_s] = target;
        s->call(method, p, reply);
    } else {
        failed(tr("A linked chat can't do that"), u"ERROR_CODE_UNIMPLEMENTED"_s);
    }
}

void LinkedChats::passToAll(const Group &g, const QString &method, const QVariantMap &params, const Reply &reply)
{
    // one answer for all: the first error, if any
    auto left = std::make_shared<int>(int(g.members.size()));
    auto error = std::make_shared<QVariantMap>();
    for (const Member &m : g.members) {
        const auto one = [left, error, reply](const QVariantMap &, const QVariantMap &e) {
            if (error->isEmpty())
                *error = e;
            if (--*left == 0 && reply)
                reply({}, *error);
        };
        Service *s = byName(nameForId(m.chat));
        if (!s || !s->isConnected()) {
            one({}, {});
            continue;
        }
        QVariantMap p = params;
        p[u"chat_id"_s] = m.chat;
        s->call(method, p, one);
    }
}

// read up to a message: in each network, up to its newest one not after it
void LinkedChats::markRead(const Group &g, const QVariantMap &params)
{
    const QString upTo = params.value(u"up_to_message_id"_s).toString();
    for (const auto &sub : m_subs) {
        if (sub->kind != "messages"_L1 || sub->group != g.id || !sub->sent.contains(upTo))
            continue;
        const qint64 ms = sub->merge.timeOf(upTo);
        for (int i = 0; i < g.members.size() && i < sub->merge.sources(); ++i) {
            const Member &m = g.members.at(i);
            const MemberView *v = m_chats.value(m.chat);
            const QVariantMap chat = v ? v->object() : QVariantMap();
            Service *s = byName(nameForId(m.chat));
            const QString newest = sub->merge.newest(i, ms);
            if (!s || !s->isConnected() || newest.isEmpty()
                || !(chat.value(u"unread"_s).toInt() > 0 || chat.value(u"marked_unread"_s).toBool()))
                continue;
            s->call(u"chat_mark_read"_s, {{u"chat_id"_s, m.chat}, {u"up_to_message_id"_s, newest}}, Reply());
        }
        return;
    }
}

void LinkedChats::search(const Group &g, const QVariantMap &params, const Reply &reply)
{
    const QString query = params.value(u"query"_s).toString();
    const QString before = params.value(u"before"_s).toString();
    std::shared_ptr<Search> s = m_search;
    // the next page of the last one, or a new one
    if (before.isEmpty() || !s || s->group != g.id || s->query != query || s->lastShown != before || s->waiting > 0) {
        s = std::make_shared<Search>();
        s->group = g.id;
        s->query = query;
        for (const Member &m : g.members) {
            Service *service = byName(nameForId(m.chat));
            if (service && service->isConnected())
                s->parts << Search::Part{.chat = m.chat, .hits = {}, .last = {}, .more = true};
        }
        m_search = s;
    }
    s->limit = std::clamp(params.value(u"limit"_s).toInt(), 1, 200);
    s->reply = reply;
    searchMore(s);
}

void LinkedChats::searchMore(const std::shared_ptr<Search> &s)
{
    // each needs a hit in hand to be compared, or to have none left
    for (Search::Part &p : s->parts) {
        if (!p.hits.isEmpty() || !p.more)
            continue;
        ++s->waiting;
        const int at = int(&p - s->parts.data());
        byName(nameForId(p.chat))->call(u"search_messages"_s,
            {{u"chat_id"_s, p.chat}, {u"query"_s, s->query}, {u"limit"_s, s->limit}, {u"before"_s, p.last}},
            [this, s, at](const QVariantMap &r, const QVariantMap &e) {
                Search::Part &p = s->parts[at];
                p.hits = r.value(u"messages"_s).toList();
                p.more = e.isEmpty() && r.value(u"more"_s).toBool() && !p.hits.isEmpty();
                if (!p.hits.isEmpty())
                    p.last = p.hits.last().toMap().value(u"id"_s).toString();
                // (not from inside its loop: an answer may come at once)
                if (--s->waiting == 0)
                    QTimer::singleShot(0, this, [this, s] { searchMore(s); });
            });
    }
    if (s->waiting > 0 || !s->reply)
        return;
    QVariantList page;
    while (page.size() < s->limit) {
        Search::Part *best = nullptr;
        qint64 at = -1;
        bool starved = false;
        for (Search::Part &p : s->parts) {
            if (p.hits.isEmpty()) {
                starved = starved || p.more;
                continue;
            }
            const qint64 ms = p.hits.first().toMap().value(u"t_ms"_s).toLongLong();
            if (ms > at) {
                at = ms;
                best = &p;
            }
        }
        // one ran out in the middle of the page: what is sure for now
        if (!best || starved)
            break;
        page << best->hits.takeFirst();
    }
    const bool more = std::any_of(s->parts.cbegin(), s->parts.cend(), [](const Search::Part &p) { return p.more || !p.hits.isEmpty(); });
    if (!page.isEmpty())
        s->lastShown = page.last().toMap().value(u"id"_s).toString();
    const Reply reply = std::exchange(s->reply, {});
    if (m_search == s)
        reply({{u"messages"_s, page}, {u"more"_s, more}}, {});
}
