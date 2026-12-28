// Chats of different networks linked in one: the same person on WhatsApp,
// Telegram and Signal as one conversation. To the rest of the app it is one
// more service ("linked", chats "ln:<id>"), so the tabs, the list, the
// bubbles and the search work with it as with any other.
//
// It keeps no messages of its own. Each network's own store in the app (the
// bridge daemon's database, which deletes nothing, not even when the account
// is logged out; TDLib's; libsession's) is read through that service's views
// and put in order by the time each was sent (merge.h). A message keeps its
// id, so whatever is done to one goes straight to its own network.
#pragma once

#include "groups.h"
#include "merge.h"
#include "service.h"

#include <QHash>
#include <QPointer>
#include <QSet>

#include <memory>
#include <vector>

namespace whatevr::v2 {
class ViewUpdate;
class MessageRow;
class ChatRow;
}

namespace linked { class MemberView; }

class LinkedChats : public Service
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // [{id, name, target, members: [{chat, name, service, avatar, here}]}]:
    // here: its network can be written to now
    Q_PROPERTY(QVariantList groups READ groups NOTIFY groupsChanged)
    Q_PROPERTY(int unread READ unread NOTIFY groupsChanged)

public:
    static constexpr QLatin1StringView name{"linked"};

    // (no default parent: QML has to come through create())
    explicit LinkedChats(QObject *parent);
    ~LinkedChats() override;
    static LinkedChats *instance();
    static LinkedChats *create(QQmlEngine *, QJSEngine *);

    QVariantList groups() const;
    int unread() const;
    Q_INVOKABLE QVariantMap group(const QString &id) const;
    // a new group (id empty) or a changed one; its id, or "" when it can't be
    // saved. Two chats at least
    Q_INVOKABLE QString save(const QString &id, const QString &name, const QStringList &chats);
    Q_INVOKABLE void remove(const QString &id);
    // the member an answer goes to: the one chosen, while its network is
    // there, or else the one of the newest message
    Q_INVOKABLE QString targetOf(const QString &id) const;
    Q_INVOKABLE void setTarget(const QString &id, const QString &chat);
    // the group's first member that somebody is typing in, by a map of chat
    // id -> TypingRow; for the window's own map
    Q_INVOKABLE QVariantMap typingIn(const QVariantMap &typing) const;

    QString serviceName() const override { return QString(name); }
    bool isConnected() const override { return true; }
    quint64 subscribe(View *view, const QString &viewName, const QVariantMap &params, uint limit) override;
    void unsubscribe(quint64 sub) override;
    void extend(quint64 sub, uint count, bool older) override;
    double call(const QString &method, const QVariantMap &params, const QJSValue &callback) override;
    void call(const QString &method, const QVariantMap &params, Reply reply) override;

Q_SIGNALS:
    void groupsChanged();

private:
    struct Sub;
    struct Search;

    linked::Group *find(const QString &id);
    const linked::Group *find(const QString &id) const;
    void store();
    // the members' chats, watched as long as a group has them
    void watch();
    void chatChanged();
    void fillChat(const linked::Group &g, whatevr::v2::ChatRow *row) const;
    static bool wanted(const whatevr::v2::ChatRow &row, const QVariantMap &params);
    void sendChats(Sub &sub);
    void sendChat(Sub &sub);
    void openMessages(Sub &sub);
    void openPresence(Sub &sub);
    // what changed, soon: many rows come at once
    void pumpLater(Sub &sub);
    void pump(quint64 id);
    void emitUpdate(Sub &sub, whatevr::v2::ViewUpdate &u);

    void markRead(const linked::Group &g, const QVariantMap &params);
    void search(const linked::Group &g, const QVariantMap &params, const Reply &reply);
    void searchMore(const std::shared_ptr<Search> &s);
    void passToAll(const linked::Group &g, const QString &method, const QVariantMap &params, const Reply &reply);

    QString m_file;
    QList<linked::Group> m_groups;
    QHash<QString, linked::MemberView *> m_chats; // member chat -> its "chat" view
    std::vector<std::unique_ptr<Sub>> m_subs;
    quint64 m_nextSub = 1;
    bool m_changeQueued = false;
    std::shared_ptr<Search> m_search; // the last one, for its next page
};
