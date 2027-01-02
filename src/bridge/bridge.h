// Networks through the bridge (Messenger, ...): a library in Go (bridged/)
// that runs mautrix bridgev2 network connectors with a local store in place of
// Matrix, and talks JSON through four C functions (kmbridge.h).
// BridgedConnection is that library, loaded once for all networks; a
// BridgeClient per network turns the bridge's rooms and
// events into the rows whatevrd sends (ChatRow, MessageRow, ...), so the same
// QML draws them, and runs the same methods (send_text, chat_mark_read, ...).
//
// Ids: chat "<prefix>:<room id>", message "<prefix>:<room id>/<event id>",
// person "<prefix>:<user id>"; Messenger's prefix is "fb".
//
// QML: the singleton Bridges, for each network's login (Bridges.client(name)).
#pragma once

#include "kmbridge.h"
#include "platform.h"
#include "service.h"

#include <QPointer>
#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QPointer>
#include <QSet>
#include <QTimer>

#include <functional>

namespace whatevr::v2 {
class ChatRow;
class MessageRow;
class ViewUpdate;
}

class BridgedConnection : public QObject
{
    Q_OBJECT

public:
    using Callback = std::function<void(const QJsonObject &result, const QJsonObject &error)>;

    explicit BridgedConnection(QObject *parent = nullptr);
    ~BridgedConnection() override;
    static BridgedConnection *instance();

    bool isUp() const { return m_up; }
    // why it does not run, for the user; empty while it starts
    QString error() const { return m_error; }
    void request(const QString &method, const QJsonObject &params, Callback cb = {});
    // how long an answer is waited for, in ms
    void setPatience(int ms) { m_patience = ms; }

Q_SIGNALS:
    // isUp() or error()
    void upChanged();
    void hello(const QJsonObject &info);
    void update(const QJsonObject &u);

private:
    static void fromBridge(void *context, const uint8_t *data, int32_t size);
    bool load();
    void start();
    void setError(const QString &why);
    void onMessage(const QByteArray &raw);

    decltype(&kmb_start) m_start = nullptr;
    decltype(&kmb_send) m_send = nullptr;
    decltype(&kmb_stop) m_stop = nullptr;
    int64_t m_handle = 0;
    QTimer m_retry;
    QString m_error;
    QHash<qint64, Callback> m_pending;
    qint64 m_nextId = 1;
    int m_patience = 30000;
    bool m_up = false;
    bool m_lookedForOld = false;
};

class BridgeClient : public Service
{
    Q_OBJECT
    Q_PROPERTY(QString network READ network CONSTANT)
    Q_PROPERTY(QString display READ display CONSTANT)
    // the bridge runs; if not: why, or empty while it starts
    Q_PROPERTY(bool daemonUp READ daemonUp NOTIFY stateChanged)
    Q_PROPERTY(QString bridgeError READ bridgeError NOTIFY stateChanged)
    // logged in: the chats can be shown
    Q_PROPERTY(bool ready READ isConnected NOTIFY stateChanged)
    // an account is there with its chats, but the network has logged it out
    // (the device removed on the phone, say): nothing comes or goes until a
    // new login
    Q_PROPERTY(bool loggedOut READ loggedOut NOTIFY stateChanged)
    // the login page instead of the chats: no account yet, or the first one's
    // login still has steps. Messenger's account is there as soon as its
    // cookies are taken, but then come the history's choice and the PIN
    Q_PROPERTY(bool needsLogin READ needsLogin NOTIFY stateChanged)
    // [{id, name, description}]
    Q_PROPERTY(QVariantList flows READ flows NOTIFY stateChanged)
    // [{id, name, state, error, message}]
    Q_PROPERTY(QVariantList logins READ logins NOTIFY stateChanged)
    // the login step on show (bridgev2's LoginStep as a map), empty when none
    Q_PROPERTY(QVariantMap step READ step NOTIFY stepChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    // the cookies step in a window of the app's own (kmessaging-weblogin):
    // possible for the step on show; open now
    Q_PROPERTY(bool webLoginAvailable READ webLoginAvailable NOTIFY stepChanged)
    Q_PROPERTY(bool webLoginOpen READ webLoginOpen NOTIFY webLoginOpenChanged)
    Q_PROPERTY(int unread READ unread NOTIFY unreadChanged)
    // the new chat dialog: people matching the last findPeople(), and whether
    // the network's own search for more is still running
    Q_PROPERTY(QVariantList people READ people NOTIFY peopleChanged)
    Q_PROPERTY(bool peopleSearching READ peopleSearching NOTIFY peopleChanged)
    Q_PROPERTY(QString peopleError READ peopleError NOTIFY peopleChanged)
    // new groups: {min, max, name} (people besides you; can it be named), empty if none
    Q_PROPERTY(QVariantMap groupCaps READ groupCaps NOTIFY peopleChanged)

public:
    BridgeClient(const QString &network, const QString &display, const QString &prefix, QObject *parent = nullptr);

    QString network() const { return m_network; }
    QString display() const { return m_display; }
    QString prefix() const { return m_prefix; }
    bool daemonUp() const;
    QString bridgeError() const;
    bool loggedOut() const;
    bool needsLogin() const { return !isConnected() || m_firstLogin; }
    QVariantList flows() const { return m_flows; }
    QVariantList logins() const { return m_logins; }
    QVariantMap step() const { return m_step; }
    bool busy() const { return m_busy; }
    QString lastError() const { return m_lastError; }
    bool webLoginAvailable() const;
    bool webLoginOpen() const { return !m_webLogin.isNull(); }
    int unread() const { return m_unread; }
    QVariantList people() const { return m_people; }
    bool peopleSearching() const { return m_peopleSearching; }
    QString peopleError() const { return m_peopleError; }
    QVariantMap groupCaps() const { return m_groupCaps; }
    void setEngine(QJSEngine *e) { m_engine = e; }

    Q_INVOKABLE void startLogin(const QString &flow);
    Q_INVOKABLE void submitLogin(const QVariantMap &input);
    // the cookies step: a pasted cURL command, Cookie header or JSON object
    Q_INVOKABLE void submitCookies(const QString &pasted);
    // the cookies step: the network's page in a window of its own; its
    // session's cookies are submitted once logged in there (src/weblogin)
    Q_INVOKABLE void openWebLogin();
    Q_INVOKABLE void closeWebLogin();
    Q_INVOKABLE void cancelLogin();
    Q_INVOKABLE void logout(const QString &loginId);
    // cookie name -> value from what the user pasted
    Q_INVOKABLE static QVariantMap parseCookies(const QString &pasted);

    // people known from the chats at once, then the network's search results
    Q_INVOKABLE void findPeople(const QString &query);
    // a feature beyond the common ones: "star", "delete_for_me", "played", "presence"
    Q_INVOKABLE bool can(const QString &feature) const;
    // the direct chat with a person (made if needed): chatStarted or chatStartFailed
    Q_INVOKABLE void startChat(const QString &userId);
    // a group with these people (ids from people), named if name isn't empty:
    // chatStarted or chatStartFailed
    Q_INVOKABLE void createGroup(const QStringList &userIds, const QString &name);

    // Service
    QString serviceName() const override { return m_network; }
    bool isConnected() const override;
    QString memoryCounts() const override;
    bool keepsHistory() const override { return daemonUp(); }
    quint64 subscribe(View *view, const QString &viewName, const QVariantMap &params, uint limit) override;
    void unsubscribe(quint64 sub) override;
    void extend(quint64 sub, uint count, bool older) override;
    double call(const QString &method, const QVariantMap &params, const QJSValue &callback) override;
    void call(const QString &method, const QVariantMap &params, Reply reply) override;

    // ids
    QString chatKey(const QString &room) const { return m_prefix + u':' + room; }
    QString messageKey(const QString &room, const QString &event) const { return m_prefix + u':' + room + u'/' + event; }
    QString roomOf(const QString &id) const;
    QString eventOf(const QString &id) const;

Q_SIGNALS:
    void stateChanged();
    void stepChanged();
    void busyChanged();
    void lastErrorChanged();
    void webLoginOpenChanged();
    void unreadChanged();
    void peopleChanged();
    void chatStarted(const QString &chatId);
    void chatStartFailed(const QString &message);

private:
    struct Sub {
        quint64 id = 0;
        QPointer<View> view;
        QString kind; // chats, chat, messages, self, typing, notifications
        QVariantMap params;
        QString room;
        uint limit = 0;
        QMap<QString, QJsonObject> events; // id -> row, the window
        QString oldest;                    // event id of the oldest in the window
        bool exhausted = false;
        // pages on their way, and what changed or went since they were asked
        // for: a page may have been read before that
        int asking = 0;
        QHash<QString, QJsonObject> changed;
        QSet<QString> gone;
    };
    // a page's messages into the window and the update, as they are by now
    void takePage(Sub &sub, const QJsonObject &page, whatevr::v2::ViewUpdate *u);
    void pageEnded(Sub &sub);
    bool beyondWindow(const Sub &sub, const QJsonObject &ev) const;

    void onHello(const QJsonObject &info);
    void onUpdate(const QJsonObject &u);
    void onUpConnectionChanged();
    void setStep(const QVariantMap &step);
    void setBusy(bool b);
    void setError(const QString &e);
    void stepReply(const QJsonObject &result, const QJsonObject &error);
    void loadChats();
    void recountUnread();

    void emitUpdate(Sub &sub, whatevr::v2::ViewUpdate &u);
    void fullChats(Sub &sub);
    // what the network has before the oldest message kept here
    void requestOlder(const QString &room, const Reply &reply);
    void olderEnded(const QString &room);
    // the account's own name and picture (the first login's), for "self"
    void sendSelf(Sub &sub);
    // the person of a DM: online, last seen (WhatsApp)
    void sendPresence(Sub &sub);
    // the list's last messages with or without the deleted ones
    void hideDeletedChanged();
    void roomChanged(const QString &room);
    void roomGone(const QString &room);
    void sendChat(Sub &sub);
    void fetchHistory(quint64 subId, int limit);
    void askAgain(const QString &event);
    void eventChanged(const QJsonObject &ev, bool live);
    void sendTyping(const QString &room);
    void notify(const QJsonObject &ev);

    void fillChat(const QJsonObject &room, whatevr::v2::ChatRow *row) const;
    void fillMessage(const QJsonObject &ev, whatevr::v2::MessageRow *row) const;
    QString previewText(const QString &preview) const;
    std::string sortKey(const QJsonObject &ev) const;

    void runMethod(const QString &method, const QVariantMap &params, Reply reply);
    void scheduleReload();
    static QVariant localized(const QVariant &v);
    QVariantList searchChats(const QString &query, int limit) const;

    QString m_network, m_display, m_prefix;
    QJSEngine *m_engine = nullptr;
    QVariantList m_flows, m_logins;
    QVariantMap m_step;
    QString m_process;
    // a login begun with no account, not yet complete or cancelled
    bool m_firstLogin = false;
    void setFirstLogin(bool on);
    bool m_busy = false;
    QString m_lastError;
    void webLoginEnded(const QByteArray &answer, const QString &trouble);
    QPointer<WebLogin> m_webLogin;
    int m_unread = 0;
    bool m_chatsLoaded = false;

    QHash<QString, QJsonObject> m_rooms;
    // room -> the daemon's last presence update for its person
    QHash<QString, QJsonObject> m_presence;
    QHash<quint64, Sub> m_subs;
    quint64 m_nextSub = 1;
    // room -> user -> until (ms)
    QHash<QString, QHash<QString, qint64>> m_typing;
    QTimer m_typingTimer;
    // profile and state updates come in bursts during a sync: one reload after them
    QTimer m_reloadTimer;
    // a profile changed: maybe the account's own; asked again with the reload
    bool m_helloAgain = false;
    bool m_loading = false, m_reloadAgain = false;
    // goes up when the accounts are others: answers asked for before are not theirs
    int m_accountsNo = 0;
    void forgetAccounts();
    QVariantList m_people;
    bool m_peopleSearching = false;
    QString m_peopleError;
    quint64 m_peopleGen = 0;
    // the network's search waits for the typing to pause
    QTimer m_peopleTimer;
    QString m_peopleQuery;
    void searchPeopleRemote();
    QVariantMap personRow(const QJsonObject &p) const;
    QVariantMap m_groupCaps;
    // a room the daemon just made: into the list, then chatStarted
    void openNewRoom(const QString &room);
    // rooms older messages are being fetched for (with the try's number), and
    // those that have none
    QHash<QString, int> m_olderAsked;
    int m_olderTry = 0;
    QSet<QString> m_noOlder;
    QSet<QString> m_seen; // event ids already shown, so only new ones notify
    QSet<QString> m_notified;
};

class Bridges : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QStringList names READ names CONSTANT)

public:
    // no default argument: QML has to come through create() and share this instance
    explicit Bridges(QObject *parent);
    ~Bridges() override;
    static Bridges *create(QQmlEngine *engine, QJSEngine *);
    static Bridges *instance();

    QStringList names() const;
    Q_INVOKABLE BridgeClient *client(const QString &network) const;
    // the client an id ("fb:...") belongs to, or none
    BridgeClient *forId(const QString &id) const;
    QList<BridgeClient *> clients() const { return m_clients; }

private:
    QList<BridgeClient *> m_clients;
};
