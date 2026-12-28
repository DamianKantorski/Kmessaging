// SessionClient's side that needs no libsession: the singleton, its
// properties, and the Service plumbing (views and method calls). The rest is
// in the other session_*.cpp files, or session_off.cpp in a build without it.
#include "session.h"

#include "view.h"
#include "whatevr/v2/frame.pb.h"

#include <QJSEngine>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QTimer>

Q_LOGGING_CATEGORY(lcSession, "kmessaging.session", QtInfoMsg)
// libsession's own log (its network, its database): warnings, everything
// with QT_LOGGING_RULES="kmessaging.session.lib.debug=true"
Q_LOGGING_CATEGORY(lcSessionLib, "kmessaging.session.lib", QtInfoMsg)

namespace v2 = whatevr::v2;
using namespace Qt::StringLiterals;

SessionClient *SessionClient::s_self = nullptr;

SessionClient *SessionClient::create(QQmlEngine *, QJSEngine *)
{
    auto *c = s_self ? s_self : new SessionClient(nullptr);
    QQmlEngine::setObjectOwnership(c, QQmlEngine::CppOwnership);
    return c;
}

SessionClient *SessionClient::instance()
{
    return s_self;
}

bool SessionClient::available() const
{
#ifdef KMESSAGING_SESSION
    return true;
#else
    return false;
#endif
}

bool SessionClient::isSessionId(const QString &text)
{
    static const QRegularExpression re(u"^05[0-9a-fA-F]{64}$"_s);
    return re.match(text.trimmed()).hasMatch();
}

bool SessionClient::can(const QString &feature) const
{
    // what libsession's client has today: text, files, replies, deleting,
    // reactions (ours: packaging/libsession/0002-reactions.patch)
    static const QStringList features{u"media"_s, u"reply"_s, u"delete_for_me"_s, u"delete_for_everyone"_s,
                                      u"forward"_s, u"pin"_s, u"mute"_s, u"mark_unread"_s, u"react"_s};
    return available() && features.contains(feature);
}

void SessionClient::setBusy(bool b)
{
    if (m_busy == b)
        return;
    m_busy = b;
    Q_EMIT busyChanged();
}

void SessionClient::setError(const QString &e)
{
    if (m_error == e)
        return;
    m_error = e;
    Q_EMIT errorChanged();
}

void SessionClient::setOnline(bool c)
{
    if (m_online == c)
        return;
    m_online = c;
    Q_EMIT onlineChanged();
}

// ---------------------------------------------------------------- views

void SessionClient::emitUpdate(Sub &sub, v2::ViewUpdate &u)
{
    if (!sub.view)
        return;
    u.set_sub(sub.id);
    sub.view->applyUpdate(u);
}

quint64 SessionClient::subscribe(View *view, const QString &viewName, const QVariantMap &params, uint limit)
{
    const quint64 id = m_nextSub++;
    Sub sub;
    sub.id = id;
    sub.view = view;
    sub.kind = viewName;
    sub.params = params;
    sub.limit = limit ? limit : 60;
    const QString chatId = params.value(u"chat_id"_s).toString();
    if (chatId.startsWith("se:"_L1))
        sub.chat = chatId.mid(3).section(u'/', 0, 0);
    m_subs.insert(id, sub);
    view->subscribed(id, {});
    qCDebug(lcSession) << "subscribe" << viewName << params;
    // the first rows after this call returns, as a daemon would send them
    QTimer::singleShot(0, this, [this, id] {
        auto it = m_subs.find(id);
        if (it == m_subs.end())
            return;
        Sub &s = *it;
        if (s.kind == "chats"_L1) {
            if (m_chatsLoaded || !available())
                fullChats(s);
        } else if (s.kind == "chat"_L1) {
            sendChat(s);
        } else if (s.kind == "messages"_L1) {
            if (!m_ready && s.view)
                s.view->subscribeFailed(u"ERROR_CODE_UNAVAILABLE"_s, tr("Not logged in"));
            else
                fetchHistory(id, int(s.limit), false);
        } else if (s.kind == "self"_L1) {
            sendSelf(s);
        } else {
            // typing, notifications, presence: nothing to start with
            v2::ViewUpdate u;
            u.set_reset(true);
            u.mutable_ready();
            emitUpdate(s, u);
        }
    });
    return id;
}

void SessionClient::unsubscribe(quint64 sub)
{
    m_subs.remove(sub);
}

void SessionClient::extend(quint64 sub, uint count, bool older)
{
    auto it = m_subs.find(sub);
    if (it == m_subs.end())
        return;
    if (it->kind != "messages"_L1 || !older || it->exhausted) {
        v2::ViewUpdate u;
        u.mutable_ready()->set_exhausted(true);
        emitUpdate(*it, u);
        return;
    }
    if (!it->loading)
        fetchHistory(sub, int(count), true);
}

// ---------------------------------------------------------------- methods

double SessionClient::call(const QString &method, const QVariantMap &params, const QJSValue &callback)
{
    QPointer<SessionClient> self(this);
    QJSValue cb = callback;
    runMethod(method, params, [self, cb](const QVariantMap &result, const QVariantMap &error) mutable {
        if (!self)
            return;
        if (!error.isEmpty())
            qCWarning(lcSession) << "method failed:" << error.value(u"message"_s).toString();
        QJSEngine *e = qjsEngine(self);
        if (!cb.isCallable() || !e)
            return;
        cb.call({error.isEmpty() ? e->toScriptValue(result) : QJSValue(QJSValue::NullValue),
                 error.isEmpty() ? QJSValue(QJSValue::NullValue) : e->toScriptValue(error)});
    });
    return 0;
}

void SessionClient::call(const QString &method, const QVariantMap &params, Reply reply)
{
    runMethod(method, params, std::move(reply));
}

QString SessionClient::memoryCounts() const
{
    return u"%1 views, %2 notified"_s.arg(m_subs.size()).arg(m_notified.size());
}
