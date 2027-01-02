// Session through libsession-util's client (session::client::Client), in this
// process, as Telegram goes through TDLib.
//
// libsession keeps the account, its conversations and messages in an
// encrypted SQLite database under AppDataLocation/session, talks to the
// network itself (onion requests to the account's swarm), and reports every
// change; this class turns its conversations and messages into the rows the
// views take (ChatRow, MessageRow, ...) and runs the methods (send_text,
// chat_mark_read, ...) on it.
//
// Ids: chat "se:<66 hex digits of the Session ID>", message
// "se:<Session ID>/<message id>", person "se:<Session ID>".
//
// QML: the singleton SessionNet, for the account (create, restore, the
// recovery phrase); everything else goes through View and Messenger.
//
// Built without libsession (KMESSAGING_SESSION off) it is there all the same,
// with `available` false, so the QML needs no second version.
#pragma once

#include "dbcopies.h"
#include "service.h"

#include <QHash>
#include <QMap>
#include <QPointer>
#include <QQmlEngine>
#include <QSet>

#include <memory>
#include <vector>

namespace whatevr::v2 {
class ChatRow;
class MessageRow;
class ViewUpdate;
}

namespace session::client {
class AnyConversation;
struct Message;
struct callbacks;
}

class View;

class SessionClient : public Service
{
    Q_OBJECT
    QML_NAMED_ELEMENT(SessionNet)
    QML_SINGLETON

    // built with libsession at all
    Q_PROPERTY(bool available READ available CONSTANT)
    // an account is open: the chats can be shown
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    // the network answers (a path to the swarm is built); the chats are
    // there either way, from the database
    Q_PROPERTY(bool online READ online NOTIFY onlineChanged)
    // creating or restoring an account
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString sessionId READ sessionId NOTIFY readyChanged)
    Q_PROPERTY(QString displayName READ displayName NOTIFY displayNameChanged)
    Q_PROPERTY(int unread READ unread NOTIFY unreadChanged)
    Q_PROPERTY(QString display READ display CONSTANT)
    // the database's key is in the wallet (KeyWallet); it is, and did not
    // come from it (error says why)
    Q_PROPERTY(bool keyInWallet READ keyInWallet NOTIFY keyChanged)
    Q_PROPERTY(bool locked READ locked NOTIFY keyChanged)
    // what the database waits for, as Telegram's authState: "" (nothing),
    // "newer", "migrate", "migrating"
    Q_PROPERTY(QString dataState READ dataState NOTIFY dataStateChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY dataStateChanged)

public:
    // no default argument: QML has to come through create() and share this instance
    explicit SessionClient(QObject *parent);
    ~SessionClient() override;
    static SessionClient *create(QQmlEngine *engine, QJSEngine *);
    static SessionClient *instance();

    static constexpr QLatin1StringView name{"session"};

    bool available() const;
    bool ready() const { return m_ready; }
    bool online() const { return m_online; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QString sessionId() const { return m_sessionId; }
    QString displayName() const { return m_displayName; }
    int unread() const { return m_unread; }
    bool keyInWallet() const { return m_keyInWallet; }
    bool locked() const { return m_locked; }
    QString dataState() const { return m_dataState; }
    bool canGoBack() const { return dbcopies::usableCopy(database()) > 0; }
    // the database's folder, files and libsession's day (dbcopies.h)
    dbcopies::Database database() const;
    QString display() const { return QStringLiteral("Session"); }

    // a new account, with the name others see
    Q_INVOKABLE void createAccount(const QString &displayName);
    // an existing account from its recovery password (13 words)
    Q_INVOKABLE void restoreAccount(const QString &words);
    // the recovery password, to write down
    Q_INVOKABLE QString recoveryPassword();
    Q_INVOKABLE void setDisplayName(const QString &name);
    // this device forgets the account: its database goes
    Q_INVOKABLE void logout();
    // locked: asks the wallet again; or an empty Session, the account that
    // can't be opened set aside beside its folder
    Q_INVOKABLE void retryKey();
    Q_INVOKABLE void startOver();
    // dataState "migrate" and "newer": as Telegram's
    Q_INVOKABLE void migrate(bool copy = true);
    Q_INVOKABLE void goBack();
    // "05…" (66 hex digits), as people paste it
    Q_INVOKABLE static bool isSessionId(const QString &text);
    // what this network does beyond sending text (ChatPane, Composer)
    Q_INVOKABLE bool can(const QString &feature) const;

    // Service
    QString serviceName() const override { return QString(name); }
    // the views read the database: an open account is all they need
    bool isConnected() const override { return m_ready; }
    QString memoryCounts() const override;
    quint64 subscribe(View *view, const QString &viewName, const QVariantMap &params, uint limit) override;
    void unsubscribe(quint64 sub) override;
    void extend(quint64 sub, uint count, bool older) override;
    double call(const QString &method, const QVariantMap &params, const QJSValue &callback) override;
    void call(const QString &method, const QVariantMap &params, Reply reply) override;

Q_SIGNALS:
    void readyChanged();
    void onlineChanged();
    void busyChanged();
    void errorChanged();
    void displayNameChanged();
    void unreadChanged();
    void keyChanged();
    void dataStateChanged();
    // a chat started from its Session ID is there: open it
    void chatStarted(const QString &chatId);

private:
    // libsession's own (session_p.h), out of this header: QML and the rest
    // of the app see none of it
    struct Impl;

    struct Sub {
        quint64 id = 0;
        QPointer<View> view;
        QString kind;
        QVariantMap params;
        QString chat;        // the conversation's id string (the Session ID)
        uint limit = 60;
        bool exhausted = false;
        bool loading = false;
        // the oldest message shown: where the next page starts
        qint64 oldestMs = 0;
        qint64 oldestId = 0;
    };

    // the account and the network (session_account.cpp)
    void openClient();
    void openWith(const QByteArray &key);
    bool databaseReady();
    void setDataState(const QString &s);
    void setKeyState(bool inWallet, bool locked);
    // the key where the user wants it (KeyWallet.enabled)
    void applyKeyPolicy();
    void closeClient();
    void accountReady();
    void startNetwork();
    void loadConversations();
    void setBusy(bool b);
    void setError(const QString &e);
    void setOnline(bool c);

    // what libsession reports (session_callbacks.cpp)
    session::client::callbacks makeCallbacks();
    void putConversation(session::client::AnyConversation &&c);
    void dropConversation(const QString &convo);
    void replaceConversations(std::vector<session::client::AnyConversation> &&list, bool requests);
    void putMessages(const std::vector<session::client::Message> &msgs, bool added);
    void historyReplaced(const QString &convo);
    void chatsChanged();
    void recountUnread();

    // libsession's objects as rows (session_rows.cpp)
    void fillChat(const session::client::AnyConversation &c, whatevr::v2::ChatRow *row) const;
    void fillMessage(const session::client::Message &m, whatevr::v2::MessageRow *row) const;
    void fillSender(const session::client::Message &m, whatevr::v2::MessageRow *row) const;
    void fillStatus(const session::client::Message &m, whatevr::v2::MessageRow *row) const;
    void fillReply(const session::client::Message &m, whatevr::v2::MessageRow *row) const;
    void fillMedia(const session::client::Message &m, whatevr::v2::MessageRow *row) const;
    void fillAttachment(const session::client::Message &m, size_t index, whatevr::v2::MessageRow *row) const;
    // two or more files, all photos and videos: shown as one album
    bool isAlbum(const session::client::Message &m) const;
    void fillReactions(const session::client::Message &m, whatevr::v2::MessageRow *row) const;

    // the views (session_views.cpp)
    void emitUpdate(Sub &sub, whatevr::v2::ViewUpdate &u);
    void fullChats(Sub &sub);
    void sendChat(Sub &sub);
    void sendSelf(Sub &sub);
    void sendMessage(Sub &sub, const session::client::Message &m);
    void fetchHistory(quint64 subId, int limit, bool older);
    void notify(const session::client::Message &m);

    // files and pictures (session_media.cpp)
    void fetchFile(qint64 messageId, int index, Reply reply);
    // a message's first file, when it is a picture Qt cannot read: its JPEG
    // copy made (off the GUI thread), then the bubble sent again
    void showAgain(const session::client::Message &m);
    void ensureDisplayCopy(const session::client::Message &m, size_t index = 0);
    // a message's pictures fetched without a click (the bubble's one, or all
    // of an album's), and their JPEG copies made
    void fetchPictures(const session::client::Message &m);
    QString pictureOf(const QString &convo) const;
    void fetchPicture(const QString &convo, const QString &path);

    // the methods (session_methods.cpp): one member each, found by name
    using Method = void (SessionClient::*)(const QVariantMap &params, const Reply &reply);
    static const QHash<QString, Method> &methods();
    void runMethod(const QString &method, const QVariantMap &params, Reply reply);
    void sendText(const QVariantMap &params, const Reply &reply);
    void sendMedia(const QVariantMap &params, const Reply &reply);
    void sendAlbum(const QVariantMap &params, const Reply &reply);
    void markRead(const QVariantMap &params, const Reply &reply);
    void markUnread(const QVariantMap &params, const Reply &reply);
    void pinChat(const QVariantMap &params, const Reply &reply);
    void archiveChat(const QVariantMap &params, const Reply &reply);
    void muteChat(const QVariantMap &params, const Reply &reply);
    void blockChat(const QVariantMap &params, const Reply &reply);
    void deleteMessage(const QVariantMap &params, const Reply &reply);
    void revokeMessage(const QVariantMap &params, const Reply &reply);
    void reactMessage(const QVariantMap &params, const Reply &reply);
    void cancelSend(const QVariantMap &params, const Reply &reply);
    void retrySend(const QVariantMap &params, const Reply &reply);
    void downloadMedia(const QVariantMap &params, const Reply &reply);
    void forwardMessage(const QVariantMap &params, const Reply &reply);
    void startChat(const QVariantMap &params, const Reply &reply);
    void searchChats(const QVariantMap &params, const Reply &reply);
    void nothingToDo(const QVariantMap &params, const Reply &reply);

    static SessionClient *s_self;
    std::unique_ptr<Impl> d;
    QString m_dir;
    bool m_ready = false;
    bool m_keyInWallet = false;
    bool m_locked = false;
    QString m_dataState;
    // our libsession is about to change the database, and the user agreed
    bool m_migrate = false;
    // the wallet is asked, for the key or for a change of its place
    bool m_keyBusy = false;
    // goes up when the account goes: an answer for an earlier one is dropped
    int m_keyRound = 0;
    bool m_online = false;
    bool m_busy = false;
    QString m_error;
    QString m_sessionId;
    QString m_displayName;
    int m_unread = 0;
    bool m_chatsLoaded = false;
    QSet<qint64> m_notified;   // message ids already shown in a popup

    quint64 m_nextSub = 1;
    QHash<quint64, Sub> m_subs;
};
