// Telegram through TDLib's JSON interface, in this process.
//
// TDLib keeps the account, its database and files under
// AppDataLocation/telegram; this class turns its objects into the rows
// whatevrd sends (ChatRow, MessageRow, ...) so the same QML draws them, and
// runs the same methods (send_text, chat_mark_read, ...) on TDLib.
//
// Ids: chat "tg:<chat id>", message "tg:<chat id>/<message id>", person
// "tg:<user id>" (or "tg:<chat id>" for a channel speaking as itself).
//
// QML: the singleton Telegram, for the login (authState and the methods
// below); everything else goes through View and Messenger.
#pragma once

#include "dbcopies.h"
#include "service.h"

#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QPointer>
#include <QSet>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <functional>

namespace whatevr::v2 {
class ChatRow;
class MessageRow;
class Quote;
class Person;
class Media;
class ViewUpdate;
}

// td_receive in a loop, off the GUI thread
class TdReceiver : public QThread
{
    Q_OBJECT
public:
    using QThread::QThread;
    void stop() { m_stop = true; }
    // the app quits, TDLib was told to close: goes on until it says it has,
    // or for so long at most. True when it has
    bool drain(int ms);

Q_SIGNALS:
    void received(const QByteArray &json);

protected:
    void run() override;

private:
    std::atomic_bool m_stop{false};
    std::atomic<qint64> m_until{0};   // draining: until when (ms)
    std::atomic_bool m_closed{false};
};

class TelegramClient : public Service
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Telegram)
    QML_SINGLETON

    // "off" (never started), "starting", "api" (no api id/hash yet), "phone",
    // "qr", "code", "password", "email", "register", "ready", "closing",
    // "error", "key" (the database's key is in the wallet, and did not come
    // from it: lastError says why), "newer" (the database was changed by a
    // newer TDLib), "migrate" (ours would change it: migrate() goes on),
    // "migrating" (its copy is being made)
    Q_PROPERTY(QString authState READ authState NOTIFY authStateChanged)
    Q_PROPERTY(bool ready READ isConnected NOTIFY authStateChanged)
    // the tg://login link to show as a QR code
    Q_PROPERTY(QString qrLink READ qrLink NOTIFY authStateChanged)
    // where the code went ("Telegram app", "SMS", ...) and its length
    Q_PROPERTY(QString codeVia READ codeVia NOTIFY authStateChanged)
    Q_PROPERTY(int codeLength READ codeLength NOTIFY authStateChanged)
    Q_PROPERTY(QString passwordHint READ passwordHint NOTIFY authStateChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    // a login step is out, waiting for Telegram's answer
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool hasApiKey READ hasApiKey NOTIFY authStateChanged)
    // unread messages over unmuted chats in the main list
    Q_PROPERTY(int unread READ unread NOTIFY unreadChanged)
    // the account's chat folders, in Telegram's order: [{id, name}]
    Q_PROPERTY(QVariantList folders READ folders NOTIFY foldersChanged)
    // "newer": a copy from before the change is there, for goBack()
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY authStateChanged)
    // where its data is, for the settings page
    Q_PROPERTY(QString folder READ folder CONSTANT)
    // the database's key is in the wallet (KeyWallet)
    Q_PROPERTY(bool keyInWallet READ keyInWallet NOTIFY keyInWalletChanged)

public:
    // no default argument: QML would then build its own second copy
    // instead of taking this one from create()
    explicit TelegramClient(QObject *parent);
    ~TelegramClient() override;

    static TelegramClient *create(QQmlEngine *engine, QJSEngine *);
    static TelegramClient *instance();
    // TDLib did not close in time when the app quit: its threads still run,
    // and would abort the app as it takes its statics down (main.cpp)
    static bool leftRunning();

    QString authState() const { return m_auth; }
    QString qrLink() const { return m_qrLink; }
    QString codeVia() const { return m_codeVia; }
    int codeLength() const { return m_codeLength; }
    QString passwordHint() const { return m_passwordHint; }
    QString lastError() const { return m_lastError; }
    bool busy() const { return m_busy; }
    bool hasApiKey() const;
    int unread() const { return m_unread; }
    QVariantList folders() const { return m_folders; }
    bool keyInWallet() const { return m_keyInWallet; }
    QString folder() const { return m_dir; }
    bool canGoBack() const { return dbcopies::usableCopy(database()) > 0; }
    // the database's folder, files and TDLib's day (dbcopies.h)
    dbcopies::Database database() const;

    // starts TDLib (it starts by itself when an account is already there)
    Q_INVOKABLE void start();
    // the app's key from my.telegram.org, kept in the settings
    Q_INVOKABLE void setApiKey(int apiId, const QString &apiHash);
    Q_INVOKABLE void setPhone(const QString &phone);
    // the QR code comes by itself; these switch between it and the phone number
    Q_INVOKABLE void useQr();
    Q_INVOKABLE void usePhone();
    Q_INVOKABLE void checkCode(const QString &code);
    Q_INVOKABLE void checkPassword(const QString &password);
    Q_INVOKABLE void resendCode();
    // back to the phone number (a mistyped one)
    Q_INVOKABLE void restartLogin();
    Q_INVOKABLE void logOut();
    // authState "key": asks the wallet again; or a new login, the database
    // that can't be opened set aside in its folder
    Q_INVOKABLE void retryKey();
    Q_INVOKABLE void startOver();
    // authState "migrate": the database changed for our TDLib, a copy made
    // first (or not, when there is no room for one)
    Q_INVOKABLE void migrate(bool copy = true);
    // authState "newer": the copy our TDLib can read, in place of the
    // database
    Q_INVOKABLE void goBack();

    // Service
    QString serviceName() const override { return QString(telegram); }
    bool isConnected() const override { return m_auth == QLatin1String("ready"); }
    QString memoryCounts() const override;
    quint64 subscribe(View *view, const QString &viewName, const QVariantMap &params, uint limit) override;
    void unsubscribe(quint64 sub) override;
    void extend(quint64 sub, uint count, bool older) override;
    double call(const QString &method, const QVariantMap &params, const QJSValue &callback) override;
    void call(const QString &method, const QVariantMap &params, Reply reply) override;

Q_SIGNALS:
    void authStateChanged();
    void lastErrorChanged();
    void busyChanged();
    void unreadChanged();
    void foldersChanged();
    void keyInWalletChanged();
    // an animated emoji's effect to play over the chat (a Lottie file)
    void emojiEffect(const QString &messageId, const QString &path);
    // a picker's preview file landed (pickerItem's preview_file_id)
    void pickerFileReady(int fileId, const QString &path);

private:
    using Callback = std::function<void(const QJsonObject &)>;

    struct Sub {
        quint64 id = 0;
        QPointer<View> view;
        QString kind; // chats, chat, messages, self, typing, notifications
        QVariantMap params;
        qint64 chatId = 0;
        uint limit = 0;
        // chats: rows sent; messages: the window
        QSet<qint64> shown;
        QMap<qint64, QJsonObject> messages;
        bool loading = false;
        bool exhausted = false;
        bool readySent = false;
    };

    // TDLib
    void send(QJsonObject request, Callback cb = {});

public:
    // Telegram's downloaded files (Storage): their size, and TDLib's own
    // clean-up down to maxBytes (0 and everything: all of them). Answers
    // with the size after, -1 when TDLib isn't running
    void filesSize(std::function<void(qint64)> done);
    void trimFiles(qint64 maxBytes, std::function<void(qint64)> done);

private:
    void onReceived(const QByteArray &json);
    void handleUpdate(const QJsonObject &u);
    void onAuthState(const QJsonObject &state);
    void setAuth(const QString &state);
    // whether our TDLib may open the database now; if not, authState says
    // what it waits for
    bool databaseReady();
    void open();
    void setError(const QString &e);
    void setBusy(bool b);
    // a login request: busy until its answer, its error shown
    void loginStep(const QJsonObject &request);
    void sendParameters();
    // the database's key first (none: empty), then TDLib's parameters; a
    // key that turns out wrong goes to wrongKey
    void sendParametersWith(const QByteArray &key, std::function<void()> wrongKey);
    bool hasDatabase() const;
    void openWithWalletKey(const QString &entry);
    void openNew();
    void keyFailed(const QString &why);
    void setKeyInWallet(bool in);
    // the key where the user wants it (KeyWallet.enabled), once logged in
    void applyKeyPolicy();
    void loadChats(const QString &list);

    // caches
    void putChat(const QJsonObject &chat);
    void putUser(const QJsonObject &user);
    void putFile(const QJsonObject &file);
    QJsonObject file(const QJsonObject &embedded) const;
    // asks for a small file (avatars, thumbnails) once
    void want(const QJsonObject &file, int priority = 1);
    void playEffect(const QString &messageId, const QJsonObject &sticker);
    // a sticker or animation for the picker (telegram_files.cpp)
    QVariantMap pickerItem(const QJsonObject &item);
    QString localPath(const QJsonObject &file, bool fetch);
    void chatChanged(qint64 chatId);
    void messageChanged(qint64 chatId, const QJsonObject &message);
    void recountUnread();

    // rows
    bool inList(const QJsonObject &chat, const QString &list, qint64 *order = nullptr, bool *pinned = nullptr) const;
    void fillChat(const QJsonObject &chat, whatevr::v2::ChatRow *row);
    void fillPerson(const QJsonObject &senderId, whatevr::v2::Person *p);
    void fillMessage(const QJsonObject &m, whatevr::v2::MessageRow *row);
    void fillQuotePicture(const QJsonObject &content, whatevr::v2::Quote *q, qint64 chat, qint64 answer);
    void fillMedia(const QJsonObject &fileObj, whatevr::v2::Media *media, const QString &mime, int w, int h,
                   int durationSecs, const QJsonObject &thumbFile);
    QString personName(const QJsonObject &senderId) const;
    QString avatarOfChat(const QJsonObject &chat);
    QString avatarOfUser(qint64 userId);
    // the file a message is about (photo's biggest size, the video, ...)
    QJsonObject mainFile(const QJsonObject &content) const;

    // views
    void emitUpdate(Sub &s, whatevr::v2::ViewUpdate &u);
    void refreshChats(qint64 chatId);
    void fullChats(Sub &s);
    void fetchHistory(quint64 subId, qint64 fromId, int need);
    void upsertMessage(Sub &s, const QJsonObject &m, whatevr::v2::ViewUpdate &u);
    void refreshMessage(qint64 chatId, qint64 messageId);
    void sendSelf(Sub &s);
    void sendTyping(qint64 chatId);
    void notifyMessage(const QJsonObject &m);
    void dropNotification(qint64 chatId);

    // methods
    void runMethod(const QString &method, const QVariantMap &params, Reply reply);
    // one call from QML, unpacked (telegram_methods.cpp)
    struct Call {
        QString method;
        QVariantMap params;
        qint64 chat = 0;  // chat_id
        qint64 mchat = 0; // message_id's chat
        qint64 mid = 0;   // message_id's message
        Reply reply;
        // answers TDLib's ok (or its error)
        std::function<void(const QJsonObject &)> done;
    };
    void callSendText(const Call &call);
    void callSendMedia(const Call &call);
    void callSendAlbum(const Call &call);
    void callStickerSets(const Call &call);
    void callStickers(const Call &call);
    void callAnimations(const Call &call);
    void callMessageForward(const Call &call);
    void callSearchMessages(const Call &call);
    void callChatMarkRead(const Call &call);
    void callChatTyping(const Call &call);
    void callMediaDownload(const Call &call);
    void callMessageReact(const Call &call);
    void callMessageEdit(const Call &call);
    void callSendCancel(const Call &call);
    void callSendRetry(const Call &call);
    void callMessageRevoke(const Call &call);
    void callEmojiClick(const Call &call);
    void callMessageMarkPlayed(const Call &call);
    void callChatPin(const Call &call);
    void callChatMute(const Call &call);
    void callChatArchive(const Call &call);
    void callChatBlock(const Call &call);
    void callContactsSearch(const Call &call);
    void callChatEnsureDirect(const Call &call);
    void callSearchChats(const Call &call);
    void callNothing(const Call &call);
    void loadFolders();
    QVariantMap userResult(qint64 userId);
    void sendMedia(qint64 chat, const QVariantMap &params, Reply reply);
    void sendAlbum(qint64 chat, const QVariantMap &params, Reply reply);
    // the file to send as TDLib's inputMessageContent
    QJsonObject mediaContent(const QVariantMap &params) const;
    QJsonValue replyTo(const QString &messageId) const;
    bool parseMessageId(const QString &id, qint64 *chat, qint64 *msg) const;
    static qint64 parseChatId(const QString &id);
    QJsonObject findMessage(qint64 chat, qint64 msg) const;

    QJSEngine *m_engine = nullptr;
    int m_client = 0;
    TdReceiver *m_receiver = nullptr;
    QString m_dir;
    QString m_auth = QStringLiteral("off");
    bool m_keyInWallet = false;
    // our TDLib is about to change the database, and the user agreed
    bool m_migrate = false;
    // the wallet or TDLib is at the key: one change at a time
    bool m_keyBusy = false;
    // goes up with each TDLib client: an answer for an earlier one is dropped
    int m_keyRound = 0;
    QString m_qrLink;
    QString m_codeVia;
    int m_codeLength = 0;
    // the user picked the phone number over the QR code
    bool m_phoneLogin = false;
    QString m_passwordHint;
    QString m_lastError;
    bool m_busy = false;
    quint64 m_nextExtra = 1;
    QHash<quint64, Callback> m_callbacks;

    qint64 m_myId = 0;
    QHash<qint64, QJsonObject> m_chats;
    QHash<qint64, QJsonObject> m_users;
    QHash<int, QJsonObject> m_files;
    QSet<int> m_wanted;
    QHash<int, QSet<qint64>> m_fileChats;      // chat photos
    QHash<int, QSet<qint64>> m_fileUsers;      // profile photos
    QHash<int, QSet<QPair<qint64, qint64>>> m_fileMessages;
    // effect files being fetched -> the message to play them over
    QHash<int, QString> m_effectFiles;
    // previews a picker waits for
    QSet<int> m_pickerFiles;
    // replied-to messages outside any window: (chat, id) -> message
    QHash<QPair<qint64, qint64>, QJsonObject> m_quoted;
    QSet<QPair<qint64, qint64>> m_quoting;
    // chat -> sender -> (recording, until ms)
    QHash<qint64, QHash<QString, QPair<bool, qint64>>> m_typing;
    QTimer m_typingExpiry;
    // chat -> the newest unread incoming message, for its notification
    QHash<qint64, QJsonObject> m_notified;
    // a media send waits for the upload: temporary message id -> reply
    QHash<QPair<qint64, qint64>, Reply> m_sending;
    // TDLib before inputPhoto & co. took the InputFile right in the message
    bool m_flatMedia = false;
    bool m_chatsLoaded = false;
    QVariantList m_folders;
    // folder lists already asked for (loadChats), by key
    QSet<QString> m_loadedLists;
    int m_unread = 0;
    QTimer m_unreadTimer;

    quint64 m_nextSub = 1;
    QHash<quint64, Sub> m_subs;
};
