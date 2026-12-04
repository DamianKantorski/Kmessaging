#include "telegram.h"

#include "pbconvert.h"
#include "view.h"

#include "whatevr/v2/frame.pb.h"

#include <td/telegram/td_json_client.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QLoggingCategory>
#include <QMimeDatabase>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>

#include <QRegularExpression>

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>

#include <algorithm>
#include <limits>

Q_LOGGING_CATEGORY(lcTg, "kmessaging.telegram", QtInfoMsg)

namespace v2 = whatevr::v2;
using namespace Qt::StringLiterals;

namespace {
TelegramClient *s_instance = nullptr;

// the key Telegram gives each app at my.telegram.org: built in with
// -DKMESSAGING_TG_API_ID=... -DKMESSAGING_TG_API_HASH=..., or set at run time
// (environment, or the login page into the settings)
#ifndef KMESSAGING_TG_API_ID
#define KMESSAGING_TG_API_ID 0
#endif
#ifndef KMESSAGING_TG_API_HASH
#define KMESSAGING_TG_API_HASH ""
#endif

constexpr qint64 kTypingMs = 6000;

QString type(const QJsonObject &o)
{
    return o.value("@type"_L1).toString();
}

QJsonObject obj(const QJsonObject &o, QLatin1StringView key)
{
    return o.value(key).toObject();
}

QString str(const QJsonObject &o, QLatin1StringView key)
{
    return o.value(key).toString();
}

// TDLib sends int53 as numbers and int64 as strings
qint64 num(const QJsonValue &v)
{
    if (v.isString())
        return v.toString().toLongLong();
    return v.toInteger();
}

qint64 num(const QJsonObject &o, QLatin1StringView key)
{
    return num(o.value(key));
}

std::string sd(const QString &q)
{
    return q.toStdString();
}

// bytes that compare (memcmp) in the order of v
std::string be64(quint64 v)
{
    std::string b(8, '\0');
    for (int i = 0; i < 8; ++i)
        b[size_t(i)] = char((v >> (56 - 8 * i)) & 0xff);
    return b;
}

QString chatKey(qint64 chat)
{
    return u"tg:"_s + QString::number(chat);
}

QString messageKey(qint64 chat, qint64 msg)
{
    return u"tg:%1/%2"_s.arg(chat).arg(msg);
}

// a chat list by key: "chatListMain", "chatListArchive" or
// "chatListFolder:<id>"
QJsonObject listObject(const QString &list)
{
    if (list.startsWith("chatListFolder:"_L1))
        return QJsonObject{{"@type"_L1, u"chatListFolder"_s}, {"chat_folder_id"_L1, list.mid(15).toInt()}};
    return QJsonObject{{"@type"_L1, list}};
}

QString listKey(const QJsonObject &list)
{
    const QString t = list.value("@type"_L1).toString();
    if (t == "chatListFolder"_L1)
        return t + u':' + QString::number(list.value("chat_folder_id"_L1).toInt());
    return t;
}

// the list a chats view shows
QString subList(const QVariantMap &params)
{
    if (params.value(u"archived"_s).toBool())
        return u"chatListArchive"_s;
    const int folder = params.value(u"folder"_s).toInt();
    return folder > 0 ? u"chatListFolder:%1"_s.arg(folder) : u"chatListMain"_s;
}

QVariantMap errorMap(const QJsonObject &e)
{
    return {{u"code"_s, u"ERROR_CODE_TELEGRAM_%1"_s.arg(e.value("code"_L1).toInt())},
            {u"message"_s, e.value("message"_L1).toString()}};
}

QVariantMap errorMap(const QString &message)
{
    return {{u"code"_s, u"ERROR_CODE_INVALID_ARGUMENT"_s}, {u"message"_s, message}};
}

// Telegram's voice waveform: 5-bit samples, packed little-endian; the
// bubble draws 64 bars of 0..100
QByteArray waveform(const QString &b64)
{
    const QByteArray packed = QByteArray::fromBase64(b64.toLatin1());
    const int n = int(packed.size() * 8 / 5);
    if (n <= 0)
        return {};
    QList<int> samples;
    samples.reserve(n);
    for (int i = 0; i < n; ++i) {
        const int bit = i * 5;
        const int byte = bit / 8;
        int v = quint8(packed[byte]);
        if (byte + 1 < packed.size())
            v |= quint8(packed[byte + 1]) << 8;
        samples << ((v >> (bit % 8)) & 31);
    }
    QByteArray out(64, '\0');
    for (int i = 0; i < 64; ++i) {
        const int from = i * n / 64;
        const int to = std::max(from + 1, (i + 1) * n / 64);
        int peak = 0;
        for (int j = from; j < to && j < n; ++j)
            peak = std::max(peak, samples.at(j));
        out[i] = char(peak * 100 / 31);
    }
    return out;
}
} // namespace

namespace {
// TDLib aborts the whole app when td_receive runs in two threads at once.
// There is meant to be one receiver; should a second ever come up, the lock
// makes them take turns instead of crashing, and the log says it happened.
std::mutex g_receiveLock;
std::atomic_int g_receivers{0};
}

void TdReceiver::run()
{
    if (g_receivers.fetch_add(1) > 0)
        qCWarning(lcTg) << "a second TDLib receiver thread started" << this;
    while (!m_stop) {
        std::lock_guard lock(g_receiveLock);
        if (const char *r = td_receive(1.0))
            Q_EMIT received(QByteArray(r)); // copied before the lock goes
    }
    g_receivers.fetch_sub(1);
}

TelegramClient::TelegramClient(QObject *parent)
    : Service(parent)
{
    s_instance = this;
    m_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/telegram"_s;

    m_typingExpiry.setInterval(1000);
    connect(&m_typingExpiry, &QTimer::timeout, this, [this] {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const QList<qint64> chats = m_typing.keys();
        for (qint64 chat : chats) {
            auto &who = m_typing[chat];
            bool changed = false;
            for (auto it = who.begin(); it != who.end();) {
                if (it.value().second < now) {
                    it = who.erase(it);
                    changed = true;
                } else {
                    ++it;
                }
            }
            if (changed)
                sendTyping(chat);
        }
        if (m_typing.isEmpty())
            m_typingExpiry.stop();
    });
    m_unreadTimer.setSingleShot(true);
    m_unreadTimer.setInterval(200);
    connect(&m_unreadTimer, &QTimer::timeout, this, &TelegramClient::recountUnread);

    // an account from before: come up by ourselves, as WhatsApp does
    if (QFileInfo::exists(m_dir + u"/db/td.binlog"_s))
        QTimer::singleShot(0, this, &TelegramClient::start);
}

TelegramClient::~TelegramClient()
{
    if (m_receiver) {
        m_receiver->stop();
        m_receiver->wait(2000);
    }
    if (s_instance == this)
        s_instance = nullptr;
}

TelegramClient *TelegramClient::create(QQmlEngine *engine, QJSEngine *)
{
    auto *c = s_instance ? s_instance : new TelegramClient(nullptr);
    QQmlEngine::setObjectOwnership(c, QQmlEngine::CppOwnership);
    c->m_engine = engine;
    return c;
}

TelegramClient *TelegramClient::instance()
{
    return s_instance;
}

bool TelegramClient::hasApiKey() const
{
    QSettings st(u"kmessaging"_s, u"settings"_s);
    if (st.value(u"telegram/apiId"_s).toInt() > 0 && !st.value(u"telegram/apiHash"_s).toString().isEmpty())
        return true;
    if (qEnvironmentVariableIntValue("KMESSAGING_TG_API_ID") > 0 && qEnvironmentVariableIsSet("KMESSAGING_TG_API_HASH"))
        return true;
    return KMESSAGING_TG_API_ID > 0;
}

void TelegramClient::setApiKey(int apiId, const QString &apiHash)
{
    QSettings st(u"kmessaging"_s, u"settings"_s);
    st.setValue(u"telegram/apiId"_s, apiId);
    st.setValue(u"telegram/apiHash"_s, apiHash.trimmed());
    if (m_auth == "api"_L1)
        sendParameters();
    else
        Q_EMIT authStateChanged();
}

void TelegramClient::start()
{
    if (m_client)
        return;
    td_execute(R"({"@type":"setLogVerbosityLevel","new_verbosity_level":1})");
    m_client = td_create_client_id();
    qCInfo(lcTg) << "TDLib client" << m_client << "in process" << QCoreApplication::applicationPid();
    if (!m_receiver) {
        m_receiver = new TdReceiver(this);
        connect(m_receiver, &TdReceiver::received, this, &TelegramClient::onReceived, Qt::QueuedConnection);
        m_receiver->start();
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
            if (m_client)
                send(QJsonObject{{"@type"_L1, u"close"_s}});
            m_receiver->stop();
            m_receiver->wait(3000);
        });
    }
    setAuth(u"starting"_s);
    // any request makes the client start; its first update asks for the parameters
    send(QJsonObject{{"@type"_L1, u"getOption"_s}, {"name"_L1, u"version"_s}});
}

void TelegramClient::send(QJsonObject request, Callback cb)
{
    if (!m_client)
        return;
    if (cb) {
        const quint64 extra = m_nextExtra++;
        request.insert("@extra"_L1, QString::number(extra));
        m_callbacks.insert(extra, std::move(cb));
    }
    td_send(m_client, QJsonDocument(request).toJson(QJsonDocument::Compact).constData());
}

void TelegramClient::onReceived(const QByteArray &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (o.isEmpty())
        return;
    if (o.contains("@extra"_L1)) {
        const quint64 extra = o.value("@extra"_L1).toString().toULongLong();
        if (Callback cb = m_callbacks.take(extra))
            cb(o);
        return;
    }
    handleUpdate(o);
}

void TelegramClient::setAuth(const QString &state)
{
    if (m_auth == state)
        return;
    const bool wasReady = isConnected();
    m_auth = state;
    qCInfo(lcTg) << "auth" << state;
    Q_EMIT authStateChanged();
    if (wasReady != isConnected())
        Q_EMIT serviceConnectedChanged();
}

void TelegramClient::setError(const QString &e)
{
    if (m_lastError == e)
        return;
    m_lastError = e;
    Q_EMIT lastErrorChanged();
}

void TelegramClient::sendParameters()
{
    if (!hasApiKey()) {
        setAuth(u"api"_s);
        return;
    }
    QSettings st(u"kmessaging"_s, u"settings"_s);
    int apiId = st.value(u"telegram/apiId"_s).toInt();
    QString apiHash = st.value(u"telegram/apiHash"_s).toString();
    if (apiId <= 0 || apiHash.isEmpty()) {
        apiId = qEnvironmentVariableIntValue("KMESSAGING_TG_API_ID");
        apiHash = qEnvironmentVariable("KMESSAGING_TG_API_HASH");
    }
    if (apiId <= 0 || apiHash.isEmpty()) {
        apiId = KMESSAGING_TG_API_ID;
        apiHash = QStringLiteral(KMESSAGING_TG_API_HASH);
    }
    QDir().mkpath(m_dir);
    const QJsonObject p{
        {"@type"_L1, u"setTdlibParameters"_s},
        {"use_test_dc"_L1, qEnvironmentVariableIntValue("KMESSAGING_TG_TEST_DC") == 1},
        {"database_directory"_L1, m_dir + u"/db"_s},
        {"files_directory"_L1, m_dir + u"/files"_s},
        {"database_encryption_key"_L1, QString()},
        {"use_file_database"_L1, true},
        {"use_chat_info_database"_L1, true},
        {"use_message_database"_L1, true},
        {"use_secret_chats"_L1, false},
        {"api_id"_L1, apiId},
        {"api_hash"_L1, apiHash},
        {"system_language_code"_L1, QLocale().name().section(u'_', 0, 0)},
        {"device_model"_L1, QSysInfo::machineHostName().isEmpty() ? u"PC"_s : QSysInfo::machineHostName()},
        {"system_version"_L1, QSysInfo::prettyProductName()},
        {"application_version"_L1, QStringLiteral("Kmessaging " KMESSAGING_VERSION)},
    };
    send(p, [this](const QJsonObject &r) {
        if (type(r) == "error"_L1) {
            setError(str(r, "message"_L1));
            setAuth(u"api"_s);
        }
    });
}

void TelegramClient::onAuthState(const QJsonObject &state)
{
    const QString t = type(state);
    if (t == "authorizationStateWaitTdlibParameters"_L1) {
        sendParameters();
    } else if (t == "authorizationStateWaitPhoneNumber"_L1) {
        if (m_phoneLogin) {
            setAuth(u"phone"_s);
        } else {
            // straight to the QR code; the phone number stays one click away
            setAuth(u"starting"_s);
            send(QJsonObject{{"@type"_L1, u"requestQrCodeAuthentication"_s}, {"other_user_ids"_L1, QJsonArray()}},
                 [this](const QJsonObject &r) {
                     if (type(r) == "error"_L1) {
                         setError(str(r, "message"_L1));
                         m_phoneLogin = true;
                         setAuth(u"phone"_s);
                     }
                 });
        }
    } else if (t == "authorizationStateWaitOtherDeviceConfirmation"_L1) {
        m_qrLink = str(state, "link"_L1);
        setAuth(u"qr"_s);
        Q_EMIT authStateChanged();
    } else if (t == "authorizationStateWaitCode"_L1) {
        const QJsonObject info = obj(state, "code_info"_L1);
        const QJsonObject ct = obj(info, "type"_L1);
        const QString ctt = type(ct);
        m_codeLength = ct.value("length"_L1).toInt();
        if (ctt == "authenticationCodeTypeTelegramMessage"_L1)
            m_codeVia = tr("to the Telegram app on your other device");
        else if (ctt == "authenticationCodeTypeSms"_L1 || ctt == "authenticationCodeTypeSmsWord"_L1
                 || ctt == "authenticationCodeTypeSmsPhrase"_L1)
            m_codeVia = tr("by SMS");
        else if (ctt.contains("Call"_L1))
            m_codeVia = tr("by a phone call");
        else if (ctt == "authenticationCodeTypeFragment"_L1)
            m_codeVia = tr("through fragment.com");
        else
            m_codeVia = tr("in Telegram");
        setAuth(u"code"_s);
        Q_EMIT authStateChanged();
    } else if (t == "authorizationStateWaitPassword"_L1) {
        m_passwordHint = str(state, "password_hint"_L1);
        setAuth(u"password"_s);
        Q_EMIT authStateChanged();
    } else if (t == "authorizationStateWaitEmailAddress"_L1 || t == "authorizationStateWaitEmailCode"_L1) {
        setAuth(u"email"_s);
    } else if (t == "authorizationStateWaitRegistration"_L1) {
        setAuth(u"register"_s);
    } else if (t == "authorizationStateReady"_L1) {
        setError({});
        send(QJsonObject{{"@type"_L1, u"getMe"_s}}, [this](const QJsonObject &me) {
            if (type(me) != "user"_L1)
                return;
            m_myId = num(me, "id"_L1);
            putUser(me);
            for (Sub &s : m_subs)
                if (s.kind == "self"_L1)
                    sendSelf(s);
        });
        loadChats(u"chatListMain"_s);
        loadChats(u"chatListArchive"_s);
        m_loadedLists.clear();
        loadFolders();
        m_phoneLogin = false;
        setAuth(u"ready"_s);
    } else if (t == "authorizationStateLoggingOut"_L1 || t == "authorizationStateClosing"_L1) {
        setAuth(u"closing"_s);
    } else if (t == "authorizationStateClosed"_L1) {
        // logged out (here or from another device): start over, empty
        m_client = 0;
        m_chats.clear();
        m_users.clear();
        m_files.clear();
        m_wanted.clear();
        m_myId = 0;
        m_chatsLoaded = false;
        m_callbacks.clear();
        setBusy(false);
        setAuth(u"off"_s);
        recountUnread();
        start();
    }
}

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

void TelegramClient::handleUpdate(const QJsonObject &u)
{
    const QString t = type(u);
    if (t == "updateAuthorizationState"_L1) {
        onAuthState(obj(u, "authorization_state"_L1));
    } else if (t == "updateNewChat"_L1) {
        putChat(obj(u, "chat"_L1));
    } else if (t == "updateUser"_L1) {
        putUser(obj(u, "user"_L1));
    } else if (t == "updateFile"_L1) {
        putFile(obj(u, "file"_L1));
    } else if (t == "updateAnimatedEmojiMessageClicked"_L1) {
        // the other side tapped an animated emoji in a chat we have open
        playEffect(messageKey(num(u, "chat_id"_L1), num(u, "message_id"_L1)), obj(u, "sticker"_L1));
    } else if (t == "updateChatFolders"_L1) {
        m_folders.clear();
        const QJsonArray folders = u.value("chat_folders"_L1).toArray();
        for (const QJsonValue &v : folders) {
            const QJsonObject f = v.toObject();
            // chatFolderName {text: formattedText} now; a plain title before
            QString name = str(obj(obj(f, "name"_L1), "text"_L1), "text"_L1);
            if (name.isEmpty())
                name = str(f, "title"_L1);
            m_folders << QVariantMap{{u"id"_s, f.value("id"_L1).toInt()}, {u"name"_s, name}};
        }
        Q_EMIT foldersChanged();
        if (isConnected())
            loadFolders();
    } else if (t == "updateChatPosition"_L1) {
        const qint64 id = num(u, "chat_id"_L1);
        auto it = m_chats.find(id);
        if (it == m_chats.end())
            return;
        const QJsonObject pos = obj(u, "position"_L1);
        QJsonArray positions = it->value("positions"_L1).toArray();
        for (qsizetype i = 0; i < positions.size(); ++i) {
            if (positions.at(i).toObject().value("list"_L1) == pos.value("list"_L1)) {
                positions.removeAt(i);
                break;
            }
        }
        if (num(pos, "order"_L1) != 0)
            positions.append(pos);
        it->insert("positions"_L1, positions);
        chatChanged(id);
    } else if (t.startsWith("updateChat"_L1) && u.contains("chat_id"_L1)) {
        // updateChatTitle, Photo, LastMessage, ReadInbox, ReadOutbox,
        // IsMarkedAsUnread, NotificationSettings, Permissions, ...: the
        // fields they carry are the chat's own
        const qint64 id = num(u, "chat_id"_L1);
        if (t == "updateChatAction"_L1) {
            const QJsonObject action = obj(u, "action"_L1);
            const QString who = QString::fromUtf8(QJsonDocument(obj(u, "sender_id"_L1)).toJson(QJsonDocument::Compact));
            if (type(action) == "chatActionCancel"_L1) {
                m_typing[id].remove(who);
            } else {
                const bool recording = type(action).contains("Recording"_L1);
                m_typing[id].insert(who, {recording, QDateTime::currentMSecsSinceEpoch() + kTypingMs});
                m_typingExpiry.start();
            }
            sendTyping(id);
            return;
        }
        auto it = m_chats.find(id);
        if (it == m_chats.end())
            return;
        const qint64 oldOutbox = num(*it, "last_read_outbox_message_id"_L1);
        for (auto f = u.begin(); f != u.end(); ++f) {
            if (f.key() != "@type"_L1 && f.key() != "chat_id"_L1)
                it->insert(f.key(), f.value());
        }
        if (t == "updateChatReadInbox"_L1 && num(u, "unread_count"_L1) == 0)
            dropNotification(id);
        chatChanged(id);
        // read receipts: my messages up to here turned blue
        if (t == "updateChatReadOutbox"_L1) {
            const qint64 upTo = num(u, "last_read_outbox_message_id"_L1);
            for (Sub &s : m_subs) {
                if (s.kind != "messages"_L1 || s.chatId != id)
                    continue;
                v2::ViewUpdate vu;
                QList<QJsonObject> mine;
                for (auto m = s.messages.cbegin(); m != s.messages.cend(); ++m)
                    if (m.key() > oldOutbox && m.key() <= upTo && m->value("is_outgoing"_L1).toBool())
                        mine << m.value();
                for (const QJsonObject &m : std::as_const(mine))
                    upsertMessage(s, m, vu);
                if (vu.changes_size())
                    emitUpdate(s, vu);
            }
        }
    } else if (t == "updateNewMessage"_L1) {
        const QJsonObject m = obj(u, "message"_L1);
        const qint64 chat = num(m, "chat_id"_L1);
        for (Sub &s : m_subs) {
            if (s.kind == "messages"_L1 && s.chatId == chat) {
                v2::ViewUpdate vu;
                upsertMessage(s, m, vu);
                emitUpdate(s, vu);
            }
        }
        if (!m.value("is_outgoing"_L1).toBool())
            notifyMessage(m);
    } else if (t == "updateMessageSendSucceeded"_L1 || t == "updateMessageSendFailed"_L1) {
        const QJsonObject m = obj(u, "message"_L1);
        const qint64 chat = num(m, "chat_id"_L1);
        const qint64 oldId = num(u, "old_message_id"_L1);
        for (Sub &s : m_subs) {
            if (s.kind != "messages"_L1 || s.chatId != chat)
                continue;
            v2::ViewUpdate vu;
            if (s.messages.remove(oldId))
                vu.add_changes()->mutable_remove()->set_id(sd(messageKey(chat, oldId)));
            upsertMessage(s, m, vu);
            emitUpdate(s, vu);
        }
        if (Reply r = m_sending.take({chat, oldId})) {
            if (t == "updateMessageSendFailed"_L1)
                r({}, errorMap(obj(u, "error"_L1)));
            else
                r({{u"message_id"_s, messageKey(chat, num(m, "id"_L1))}}, {});
        }
    } else if (t == "updateMessageContent"_L1 || t == "updateMessageEdited"_L1
               || t == "updateMessageInteractionInfo"_L1 || t == "updateMessageContentOpened"_L1
               || t == "updateMessageIsPinned"_L1) {
        const qint64 chat = num(u, "chat_id"_L1);
        const qint64 id = num(u, "message_id"_L1);
        for (Sub &s : m_subs) {
            if (s.kind != "messages"_L1 || s.chatId != chat)
                continue;
            auto it = s.messages.find(id);
            if (it == s.messages.end())
                continue;
            if (t == "updateMessageContent"_L1) {
                it->insert("content"_L1, u.value("new_content"_L1));
            } else if (t == "updateMessageEdited"_L1) {
                it->insert("edit_date"_L1, u.value("edit_date"_L1));
            } else if (t == "updateMessageInteractionInfo"_L1) {
                it->insert("interaction_info"_L1, u.value("interaction_info"_L1));
            } else if (t == "updateMessageContentOpened"_L1) {
                QJsonObject c = it->value("content"_L1).toObject();
                c.insert("is_listened"_L1, true);
                it->insert("content"_L1, c);
            } else {
                it->insert("is_pinned"_L1, u.value("is_pinned"_L1));
            }
            const QJsonObject changed = *it;
            v2::ViewUpdate vu;
            upsertMessage(s, changed, vu);
            emitUpdate(s, vu);
        }
    } else if (t == "updateDeleteMessages"_L1) {
        if (u.value("from_cache"_L1).toBool())
            return;
        const qint64 chat = num(u, "chat_id"_L1);
        const QJsonArray ids = u.value("message_ids"_L1).toArray();
        // a send taken back before it went: its caller may let go of the file
        for (const QJsonValue &v : ids) {
            if (Reply r = m_sending.take({chat, num(v)}))
                r({}, errorMap(tr("The send was cancelled")));
        }
        for (Sub &s : m_subs) {
            if (s.kind != "messages"_L1 || s.chatId != chat)
                continue;
            v2::ViewUpdate vu;
            for (const QJsonValue &v : ids) {
                if (s.messages.remove(num(v)))
                    vu.add_changes()->mutable_remove()->set_id(sd(messageKey(chat, num(v))));
            }
            if (vu.changes_size())
                emitUpdate(s, vu);
        }
    }
}

// --- caches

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

void TelegramClient::playEffect(const QString &messageId, const QJsonObject &sticker)
{
    const QJsonObject f = file(obj(sticker, "sticker"_L1));
    if (f.isEmpty())
        return;
    if (obj(f, "local"_L1).value("is_downloading_completed"_L1).toBool()) {
        Q_EMIT emojiEffect(messageId, str(obj(f, "local"_L1), "path"_L1));
        return;
    }
    // played when it lands, if still fresh (putFile)
    m_effectFiles.insert(f.value("id"_L1).toInt(), messageId);
    m_wanted.remove(f.value("id"_L1).toInt());
    want(f, 32);
}

void TelegramClient::putFile(const QJsonObject &f)
{
    const int id = f.value("id"_L1).toInt();
    m_files.insert(id, f);
    const bool done = obj(f, "local"_L1).value("is_downloading_completed"_L1).toBool();
    if (done && m_effectFiles.contains(id))
        Q_EMIT emojiEffect(m_effectFiles.take(id), str(obj(f, "local"_L1), "path"_L1));
    const bool active = obj(f, "local"_L1).value("is_downloading_active"_L1).toBool();
    // a file only matters to the rows at the end of a download, or as one starts
    if (!done && !active && !m_fileMessages.contains(id))
        return;
    for (qint64 chat : m_fileChats.value(id))
        chatChanged(chat);
    for (qint64 user : m_fileUsers.value(id)) {
        for (auto it = m_chats.cbegin(); it != m_chats.cend(); ++it) {
            const QJsonObject ct = obj(*it, "type"_L1);
            if (type(ct) == "chatTypePrivate"_L1 && num(ct, "user_id"_L1) == user)
                chatChanged(it.key());
        }
        if (user == m_myId)
            for (Sub &s : m_subs)
                if (s.kind == "self"_L1)
                    sendSelf(s);
    }
    const auto refs = m_fileMessages.value(id);
    for (const auto &ref : refs)
        refreshMessage(ref.first, ref.second);
}

QJsonObject TelegramClient::file(const QJsonObject &embedded) const
{
    const int id = embedded.value("id"_L1).toInt();
    return m_files.value(id, embedded);
}

void TelegramClient::want(const QJsonObject &f, int priority)
{
    const int id = f.value("id"_L1).toInt();
    if (!id || m_wanted.contains(id))
        return;
    const QJsonObject cur = file(f);
    if (obj(cur, "local"_L1).value("is_downloading_completed"_L1).toBool())
        return;
    m_wanted.insert(id);
    send(QJsonObject{{"@type"_L1, u"downloadFile"_s}, {"file_id"_L1, id}, {"priority"_L1, priority},
                     {"offset"_L1, 0}, {"limit"_L1, 0}, {"synchronous"_L1, false}});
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

QString TelegramClient::avatarOfUser(qint64 userId)
{
    const QJsonObject user = m_users.value(userId);
    const QJsonObject small = obj(obj(user, "profile_photo"_L1), "small"_L1);
    if (small.isEmpty())
        return {};
    m_fileUsers[small.value("id"_L1).toInt()].insert(userId);
    const QJsonObject f = file(small);
    if (obj(f, "local"_L1).value("is_downloading_completed"_L1).toBool())
        return str(obj(f, "local"_L1), "path"_L1);
    want(small);
    return {};
}

QString TelegramClient::avatarOfChat(const QJsonObject &chat)
{
    const QJsonObject small = obj(obj(chat, "photo"_L1), "small"_L1);
    if (small.isEmpty())
        return {};
    m_fileChats[small.value("id"_L1).toInt()].insert(num(chat, "id"_L1));
    const QJsonObject f = file(small);
    if (obj(f, "local"_L1).value("is_downloading_completed"_L1).toBool())
        return str(obj(f, "local"_L1), "path"_L1);
    want(small);
    return {};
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

QString TelegramClient::preview(const QJsonObject &content) const
{
    const QString t = type(content);
    const QString caption = str(obj(content, "caption"_L1), "text"_L1);
    auto with = [&caption](const QString &label) { return caption.isEmpty() ? label : label + u' ' + caption; };
    if (t == "messageText"_L1)
        return str(obj(content, "text"_L1), "text"_L1);
    if (t == "messagePhoto"_L1)
        return with(tr("📷 Photo"));
    if (t == "messageVideo"_L1)
        return with(tr("🎥 Video"));
    if (t == "messageAnimation"_L1)
        return with(tr("GIF"));
    if (t == "messageVoiceNote"_L1)
        return with(tr("🎤 Voice message"));
    if (t == "messageVideoNote"_L1)
        return tr("📹 Video message");
    if (t == "messageAudio"_L1)
        return with(tr("🎵 %1").arg(str(obj(content, "audio"_L1), "title"_L1).isEmpty()
                                         ? tr("Audio") : str(obj(content, "audio"_L1), "title"_L1)));
    if (t == "messageDocument"_L1)
        return with(u"📄 "_s + str(obj(content, "document"_L1), "file_name"_L1));
    if (t == "messageSticker"_L1)
        return str(obj(content, "sticker"_L1), "emoji"_L1) + u' ' + tr("Sticker");
    if (t == "messageAnimatedEmoji"_L1)
        return str(content, "emoji"_L1);
    if (t == "messageLocation"_L1 || t == "messageVenue"_L1)
        return tr("📍 Location");
    if (t == "messageContact"_L1)
        return tr("👤 Contact");
    if (t == "messagePoll"_L1)
        return tr("📊 %1").arg(str(obj(obj(content, "poll"_L1), "question"_L1), "text"_L1));
    if (t == "messageCall"_L1)
        return tr("📞 Call");
    if (t == "messagePinMessage"_L1)
        return tr("Pinned a message");
    if (t == "messageChatAddMembers"_L1)
        return tr("Added members");
    if (t == "messageChatJoinByLink"_L1 || t == "messageChatJoinByRequest"_L1)
        return tr("Joined the group");
    if (t == "messageChatDeleteMember"_L1)
        return tr("Left the group");
    if (t == "messageChatChangeTitle"_L1)
        return tr("Changed the name to “%1”").arg(str(content, "title"_L1));
    if (t == "messageChatChangePhoto"_L1)
        return tr("Changed the group picture");
    if (t == "messageBasicGroupChatCreate"_L1 || t == "messageSupergroupChatCreate"_L1)
        return tr("Created the group");
    if (t == "messageContactRegistered"_L1)
        return tr("Joined Telegram");
    if (t == "messageScreenshotTaken"_L1)
        return tr("Took a screenshot");
    return tr("Message not supported yet");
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
            p->set_status(num(last, "id"_L1) <= num(chat, "last_read_outbox_message_id"_L1) ? v2::MESSAGE_STATUS_READ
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

QJsonObject TelegramClient::mainFile(const QJsonObject &c) const
{
    const QString t = type(c);
    if (t == "messagePhoto"_L1) {
        const QJsonArray sizes = obj(c, "photo"_L1).value("sizes"_L1).toArray();
        return sizes.isEmpty() ? QJsonObject() : obj(sizes.last().toObject(), "photo"_L1);
    }
    if (t == "messageVideo"_L1)
        return obj(obj(c, "video"_L1), "video"_L1);
    if (t == "messageAnimation"_L1)
        return obj(obj(c, "animation"_L1), "animation"_L1);
    if (t == "messageVoiceNote"_L1)
        return obj(obj(c, "voice_note"_L1), "voice"_L1);
    if (t == "messageVideoNote"_L1)
        return obj(obj(c, "video_note"_L1), "video"_L1);
    if (t == "messageAudio"_L1)
        return obj(obj(c, "audio"_L1), "audio"_L1);
    if (t == "messageDocument"_L1)
        return obj(obj(c, "document"_L1), "document"_L1);
    if (t == "messageSticker"_L1)
        return obj(obj(c, "sticker"_L1), "sticker"_L1);
    if (t == "messageAnimatedEmoji"_L1)
        return obj(obj(obj(c, "animated_emoji"_L1), "sticker"_L1), "sticker"_L1);
    return {};
}

void TelegramClient::fillMedia(const QJsonObject &fileObj, v2::Media *media, const QString &mime, int w, int h,
                               int durationSecs, const QJsonObject &thumbFile)
{
    const QJsonObject f = file(fileObj);
    const QJsonObject local = obj(f, "local"_L1);
    media->set_mime(sd(mime));
    media->set_width(uint(std::max(0, w)));
    media->set_height(uint(std::max(0, h)));
    media->set_size_bytes(quint64(std::max<qint64>(num(f, "size"_L1), num(f, "expected_size"_L1))));
    media->set_duration_ms(qint64(durationSecs) * 1000);
    if (local.value("is_downloading_completed"_L1).toBool())
        media->set_path(sd(str(local, "path"_L1)));
    media->set_downloading(local.value("is_downloading_active"_L1).toBool());
    if (!thumbFile.isEmpty()) {
        const QJsonObject tf = file(thumbFile);
        if (obj(tf, "local"_L1).value("is_downloading_completed"_L1).toBool())
            media->set_thumbnail_path(sd(str(obj(tf, "local"_L1), "path"_L1)));
        else
            want(thumbFile, 2);
    }
}

void TelegramClient::fillMessage(const QJsonObject &m, v2::MessageRow *row)
{
    const qint64 chat = num(m, "chat_id"_L1);
    const qint64 id = num(m, "id"_L1);
    const QJsonObject chatObj = m_chats.value(chat);
    row->set_id(sd(messageKey(chat, id)));
    row->set_chat_id(sd(chatKey(chat)));
    row->set_chat_name(sd(str(chatObj, "title"_L1)));
    fillPerson(obj(m, "sender_id"_L1), row->mutable_sender());
    const bool out = m.value("is_outgoing"_L1).toBool();
    row->set_from_me(out);
    row->set_t_ms(num(m, "date"_L1) * 1000);
    if (out) {
        const QString st = type(obj(m, "sending_state"_L1));
        if (st == "messageSendingStatePending"_L1)
            row->set_status(v2::MESSAGE_STATUS_PENDING);
        else if (st == "messageSendingStateFailed"_L1)
            row->set_status(v2::MESSAGE_STATUS_FAILED);
        else
            row->set_status(id <= num(chatObj, "last_read_outbox_message_id"_L1) ? v2::MESSAGE_STATUS_READ
                                                                                 : v2::MESSAGE_STATUS_SENT);
        // Telegram takes edits for two days
        if (row->status() != v2::MESSAGE_STATUS_PENDING)
            row->set_edit_until_ms((num(m, "date"_L1) + 48 * 3600) * 1000);
    }
    row->set_edited(num(m, "edit_date"_L1) > 0);
    row->set_forwarded(m.contains("forward_info"_L1) && !obj(m, "forward_info"_L1).isEmpty());
    if (m.value("is_pinned"_L1).toBool())
        row->set_pinned_until_ms(std::numeric_limits<qint64>::max());

    // reactions
    const QJsonArray reactions = obj(obj(m, "interaction_info"_L1), "reactions"_L1).value("reactions"_L1).toArray();
    for (const QJsonValue &v : reactions) {
        const QJsonObject r = v.toObject();
        const QJsonObject rt = obj(r, "type"_L1);
        if (type(rt) != "reactionTypeEmoji"_L1)
            continue;
        auto *rc = row->add_reaction_counts();
        rc->set_emoji(sd(str(rt, "emoji"_L1)));
        rc->set_count(uint(r.value("total_count"_L1).toInt()));
        rc->set_mine(r.value("is_chosen"_L1).toBool());
    }

    // what it answers
    const QJsonObject reply = obj(m, "reply_to"_L1);
    if (type(reply) == "messageReplyToMessage"_L1) {
        const qint64 rchat = num(reply, "chat_id"_L1) ? num(reply, "chat_id"_L1) : chat;
        const qint64 rid = num(reply, "message_id"_L1);
        auto *q = row->mutable_reply_to();
        q->set_message_id(sd(messageKey(rchat, rid)));
        QJsonObject quoted = findMessage(rchat, rid);
        if (quoted.isEmpty() && rid) {
            const auto key = qMakePair(rchat, rid);
            quoted = m_quoted.value(key);
            if (quoted.isEmpty() && !m_quoting.contains(key)) {
                m_quoting.insert(key);
                send(QJsonObject{{"@type"_L1, u"getMessage"_s}, {"chat_id"_L1, rchat}, {"message_id"_L1, rid}},
                     [this, key, chat, id](const QJsonObject &r) {
                         if (type(r) != "message"_L1)
                             return;
                         m_quoted.insert(key, r);
                         refreshMessage(chat, id);
                     });
            }
        }
        if (!quoted.isEmpty()) {
            fillPerson(obj(quoted, "sender_id"_L1), q->mutable_sender());
            const QString quoteText = str(obj(reply, "quote"_L1).value("text"_L1).toObject(), "text"_L1);
            q->set_text(sd((quoteText.isEmpty() ? preview(obj(quoted, "content"_L1)) : quoteText).left(300)));
        }
    }

    // the body
    const QJsonObject c = obj(m, "content"_L1);
    const QString t = type(c);
    const QString caption = str(obj(c, "caption"_L1), "text"_L1);
    row->set_fallback(sd(preview(c)));
    const QJsonObject mf = mainFile(c);
    if (!mf.isEmpty())
        m_fileMessages[mf.value("id"_L1).toInt()].insert({chat, id});
    auto track = [this, chat, id](const QJsonObject &f) {
        if (!f.isEmpty())
            m_fileMessages[f.value("id"_L1).toInt()].insert({chat, id});
        return f;
    };

    if (t == "messageText"_L1) {
        row->set_text(sd(str(obj(c, "text"_L1), "text"_L1)));
        auto *tb = row->mutable_text_body();
        const QJsonObject lp = obj(c, "link_preview"_L1);
        if (!lp.isEmpty()) {
            auto *p = tb->mutable_link_preview();
            p->set_url(sd(str(lp, "url"_L1)));
            p->set_host(sd(str(lp, "site_name"_L1)));
            p->set_title(sd(str(lp, "title"_L1)));
            p->set_description(sd(str(obj(lp, "description"_L1), "text"_L1)));
        }
    } else if (t == "messagePhoto"_L1) {
        row->set_text(sd(caption));
        const QJsonArray sizes = obj(c, "photo"_L1).value("sizes"_L1).toArray();
        if (!sizes.isEmpty()) {
            const QJsonObject big = sizes.last().toObject();
            // a size near what a bubble shows, fetched by itself
            QJsonObject thumb = sizes.first().toObject();
            for (const QJsonValue &v : sizes)
                if (v.toObject().value("width"_L1).toInt() <= 1280)
                    thumb = v.toObject();
            fillMedia(obj(big, "photo"_L1), row->mutable_image()->mutable_media(), u"image/jpeg"_s,
                      big.value("width"_L1).toInt(), big.value("height"_L1).toInt(), 0,
                      track(obj(thumb, "photo"_L1)));
        } else {
            row->mutable_image();
        }
    } else if (t == "messageVideo"_L1 || t == "messageAnimation"_L1) {
        row->set_text(sd(caption));
        const bool anim = t == "messageAnimation"_L1;
        const QJsonObject v = obj(c, anim ? "animation"_L1 : "video"_L1);
        auto *media = anim ? row->mutable_gif()->mutable_media() : row->mutable_video()->mutable_media();
        fillMedia(obj(v, anim ? "animation"_L1 : "video"_L1), media, str(v, "mime_type"_L1),
                  v.value("width"_L1).toInt(), v.value("height"_L1).toInt(), v.value("duration"_L1).toInt(),
                  track(obj(obj(v, "thumbnail"_L1), "file"_L1)));
    } else if (t == "messageVideoNote"_L1) {
        const QJsonObject v = obj(c, "video_note"_L1);
        fillMedia(obj(v, "video"_L1), row->mutable_video_note()->mutable_media(), u"video/mp4"_s,
                  v.value("length"_L1).toInt(), v.value("length"_L1).toInt(), v.value("duration"_L1).toInt(),
                  track(obj(obj(v, "thumbnail"_L1), "file"_L1)));
    } else if (t == "messageVoiceNote"_L1) {
        row->set_text(sd(caption));
        const QJsonObject v = obj(c, "voice_note"_L1);
        auto *voice = row->mutable_voice();
        fillMedia(obj(v, "voice"_L1), voice->mutable_media(), str(v, "mime_type"_L1), 0, 0,
                  v.value("duration"_L1).toInt(), {});
        const QByteArray w = waveform(str(v, "waveform"_L1));
        voice->set_waveform(std::string(w.constData(), size_t(w.size())));
        voice->set_played(c.value("is_listened"_L1).toBool() || out);
    } else if (t == "messageAudio"_L1) {
        row->set_text(sd(caption));
        const QJsonObject a = obj(c, "audio"_L1);
        fillMedia(obj(a, "audio"_L1), row->mutable_audio()->mutable_media(), str(a, "mime_type"_L1), 0, 0,
                  a.value("duration"_L1).toInt(), track(obj(obj(a, "album_cover_thumbnail"_L1), "file"_L1)));
    } else if (t == "messageDocument"_L1) {
        row->set_text(sd(caption));
        const QJsonObject d = obj(c, "document"_L1);
        auto *doc = row->mutable_document();
        fillMedia(obj(d, "document"_L1), doc->mutable_media(), str(d, "mime_type"_L1), 0, 0, 0,
                  track(obj(obj(d, "thumbnail"_L1), "file"_L1)));
        doc->set_filename(sd(str(d, "file_name"_L1)));
    } else if (t == "messageAnimatedEmoji"_L1 && obj(obj(c, "animated_emoji"_L1), "sticker"_L1).isEmpty()) {
        // an emoji without an animation of its own: a big emoji, as text
        row->set_text(sd(str(c, "emoji"_L1)));
        row->mutable_text_body();
    } else if (t == "messageSticker"_L1 || t == "messageAnimatedEmoji"_L1) {
        const bool emoji = t == "messageAnimatedEmoji"_L1;
        const QJsonObject st = obj(emoji ? obj(c, "animated_emoji"_L1) : c, "sticker"_L1);
        const QString fmt = type(obj(st, "format"_L1));
        auto *sticker = row->mutable_sticker();
        sticker->set_sticker_id(sd(QString::number(num(st, "id"_L1))));
        if (fmt == "stickerFormatWebp"_L1) {
            // small enough to fetch with the message
            want(obj(st, "sticker"_L1), 3);
            fillMedia(obj(st, "sticker"_L1), sticker->mutable_media(), u"image/webp"_s, st.value("width"_L1).toInt(),
                      st.value("height"_L1).toInt(), 0, {});
        } else {
            // Lottie (TGS) and WebM stickers, small too: the file to play,
            // and the still picture to show until it plays (or if it can't)
            const bool lottie = fmt == "stickerFormatTgs"_L1;
            want(obj(st, "sticker"_L1), 3);
            fillMedia(obj(st, "sticker"_L1), sticker->mutable_media(),
                      lottie ? u"application/x-tgsticker"_s : u"video/webm"_s, st.value("width"_L1).toInt(),
                      st.value("height"_L1).toInt(), 0, track(obj(obj(st, "thumbnail"_L1), "file"_L1)));
            sticker->set_animated(true);
            sticker->set_lottie(lottie);
        }
        if (emoji)
            sticker->set_animated_emoji(sd(str(c, "emoji"_L1)));
    } else if (t.startsWith("messageChat"_L1) || t == "messagePinMessage"_L1 || t == "messageBasicGroupChatCreate"_L1
               || t == "messageSupergroupChatCreate"_L1 || t == "messageContactRegistered"_L1
               || t == "messageScreenshotTaken"_L1) {
        QString who = personName(obj(m, "sender_id"_L1));
        if (out)
            who = tr("You");
        row->mutable_system()->set_text(sd(who.isEmpty() ? preview(c) : who + u' ' + preview(c).left(1).toLower() + preview(c).mid(1)));
    } else {
        row->set_text(sd(caption));
        row->mutable_unsupported();
    }
}

// --- views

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

void TelegramClient::fetchHistory(quint64 subId, qint64 fromId, int need)
{
    auto it = m_subs.find(subId);
    if (it == m_subs.end())
        return;
    it->loading = true;
    const QJsonObject req{{"@type"_L1, u"getChatHistory"_s}, {"chat_id"_L1, it->chatId},
                          {"from_message_id"_L1, fromId},  {"offset"_L1, 0},
                          {"limit"_L1, std::min(need, 100)}, {"only_local"_L1, false}};
    send(req, [this, subId, need](const QJsonObject &r) {
        auto it = m_subs.find(subId);
        if (it == m_subs.end())
            return;
        Sub &s = *it;
        v2::ViewUpdate u;
        int got = 0;
        if (type(r) == "messages"_L1) {
            const QJsonArray msgs = r.value("messages"_L1).toArray();
            // all of them in the window first: a reply finds what it quotes
            // even when that came later in the same answer
            QList<QJsonObject> batch;
            for (const QJsonValue &v : msgs) {
                const QJsonObject m = v.toObject();
                if (m.isEmpty())
                    continue;
                if (!s.messages.contains(num(m, "id"_L1)))
                    ++got;
                s.messages.insert(num(m, "id"_L1), m);
                batch << m;
            }
            for (const QJsonObject &m : std::as_const(batch))
                upsertMessage(s, m, u);
            // replies already shown whose quote just arrived
            QSet<qint64> arrived;
            for (const QJsonObject &m : std::as_const(batch))
                arrived.insert(num(m, "id"_L1));
            QList<QJsonObject> quoting;
            for (auto m = s.messages.cbegin(); m != s.messages.cend(); ++m)
                if (!arrived.contains(m.key()) && arrived.contains(num(obj(*m, "reply_to"_L1), "message_id"_L1)))
                    quoting << m.value();
            for (const QJsonObject &m : std::as_const(quoting))
                upsertMessage(s, m, u);
        }
        if (got > 0 && got < need && !s.messages.isEmpty()) {
            // TDLib answers from what it has first; ask on for the rest
            if (u.changes_size())
                emitUpdate(s, u);
            fetchHistory(subId, s.messages.firstKey(), need - got);
            return;
        }
        s.loading = false;
        s.exhausted = got == 0;
        u.mutable_ready()->set_exhausted(s.exhausted);
        emitUpdate(s, u);
    });
}

void TelegramClient::upsertMessage(Sub &sub, const QJsonObject &m, v2::ViewUpdate &u)
{
    const qint64 id = num(m, "id"_L1);
    sub.messages.insert(id, m);
    auto *up = u.add_changes()->mutable_upsert();
    up->set_id(sd(messageKey(sub.chatId, id)));
    up->set_sort(be64(quint64(id)));
    fillMessage(m, up->mutable_message());
}

void TelegramClient::refreshMessage(qint64 chatId, qint64 messageId)
{
    for (Sub &s : m_subs) {
        if (s.kind != "messages"_L1 || s.chatId != chatId)
            continue;
        auto it = s.messages.constFind(messageId);
        if (it == s.messages.cend()) {
            // a reply to it may sit in the window
            QList<QJsonObject> replies;
            for (auto m = s.messages.cbegin(); m != s.messages.cend(); ++m)
                if (num(obj(*m, "reply_to"_L1), "message_id"_L1) == messageId)
                    replies << m.value();
            v2::ViewUpdate u;
            for (const QJsonObject &m : std::as_const(replies))
                upsertMessage(s, m, u);
            if (u.changes_size())
                emitUpdate(s, u);
            continue;
        }
        const QJsonObject m = it.value();
        v2::ViewUpdate u;
        upsertMessage(s, m, u);
        emitUpdate(s, u);
    }
}

QJsonObject TelegramClient::findMessage(qint64 chat, qint64 msg) const
{
    for (const Sub &s : m_subs) {
        if (s.kind == "messages"_L1 && s.chatId == chat) {
            auto it = s.messages.constFind(msg);
            if (it != s.messages.cend())
                return it.value();
        }
    }
    const QJsonObject last = obj(m_chats.value(chat), "last_message"_L1);
    if (num(last, "id"_L1) == msg)
        return last;
    return m_quoted.value({chat, msg});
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

void TelegramClient::sendTyping(qint64 chatId)
{
    const auto who = m_typing.value(chatId);
    for (Sub &sub : m_subs) {
        if (sub.kind != "typing"_L1)
            continue;
        v2::ViewUpdate u;
        if (who.isEmpty()) {
            u.add_changes()->mutable_remove()->set_id(sd(chatKey(chatId)));
        } else {
            auto *up = u.add_changes()->mutable_upsert();
            up->set_id(sd(chatKey(chatId)));
            auto *row = up->mutable_typing();
            row->set_chat_id(sd(chatKey(chatId)));
            for (auto it = who.cbegin(); it != who.cend(); ++it) {
                auto *t = row->add_typists();
                fillPerson(QJsonDocument::fromJson(it.key().toUtf8()).object(), t->mutable_person());
                t->set_recording(it.value().first);
            }
        }
        emitUpdate(sub, u);
    }
    if (who.isEmpty())
        m_typing.remove(chatId);
}

void TelegramClient::notifyMessage(const QJsonObject &m)
{
    const qint64 chat = num(m, "chat_id"_L1);
    const QJsonObject c = m_chats.value(chat);
    if (c.isEmpty() || !m_chatsLoaded)
        return;
    if (obj(c, "notification_settings"_L1).value("mute_for"_L1).toInt() > 0)
        return;
    m_notified.insert(chat, m);
    for (Sub &sub : m_subs) {
        if (sub.kind != "notifications"_L1)
            continue;
        v2::ViewUpdate u;
        auto *up = u.add_changes()->mutable_upsert();
        up->set_id(sd(chatKey(chat)));
        auto *n = up->mutable_notification();
        n->set_id(sd(chatKey(chat)));
        n->set_chat_id(sd(chatKey(chat)));
        n->set_message_id(sd(messageKey(chat, num(m, "id"_L1))));
        n->set_title(sd(str(c, "title"_L1)));
        n->set_body(sd(preview(obj(m, "content"_L1))));
        fillPerson(obj(m, "sender_id"_L1), n->mutable_sender());
        n->set_avatar_path(sd(avatarOfChat(c)));
        n->set_count(uint(std::max(1, c.value("unread_count"_L1).toInt() + 1)));
        n->set_t_ms(num(m, "date"_L1) * 1000);
        n->set_sound(true);
        emitUpdate(sub, u);
    }
}

void TelegramClient::dropNotification(qint64 chatId)
{
    if (!m_notified.remove(chatId))
        return;
    for (Sub &sub : m_subs) {
        if (sub.kind != "notifications"_L1)
            continue;
        v2::ViewUpdate u;
        u.add_changes()->mutable_remove()->set_id(sd(chatKey(chatId)));
        emitUpdate(sub, u);
    }
}

// --- login

void TelegramClient::setBusy(bool b)
{
    if (m_busy == b)
        return;
    m_busy = b;
    Q_EMIT busyChanged();
}

void TelegramClient::loginStep(const QJsonObject &request)
{
    if (m_busy)
        return;
    setError({});
    setBusy(true);
    send(request, [this](const QJsonObject &r) {
        setBusy(false);
        if (type(r) == "error"_L1)
            setError(str(r, "message"_L1));
    });
}

void TelegramClient::setPhone(const QString &phone)
{
    loginStep(QJsonObject{{"@type"_L1, u"setAuthenticationPhoneNumber"_s}, {"phone_number"_L1, phone.trimmed()}});
}

void TelegramClient::useQr()
{
    m_phoneLogin = false;
    loginStep(QJsonObject{{"@type"_L1, u"requestQrCodeAuthentication"_s}, {"other_user_ids"_L1, QJsonArray()}});
}

void TelegramClient::usePhone()
{
    m_phoneLogin = true;
    setError({});
    if (m_auth == "qr"_L1)
        logOut(); // TDLib takes no phone number while a QR code waits: start over
    else
        setAuth(u"phone"_s);
}

void TelegramClient::checkCode(const QString &code)
{
    loginStep(QJsonObject{{"@type"_L1, u"checkAuthenticationCode"_s}, {"code"_L1, code.trimmed()}});
}

void TelegramClient::checkPassword(const QString &password)
{
    loginStep(QJsonObject{{"@type"_L1, u"checkAuthenticationPassword"_s}, {"password"_L1, password}});
}

void TelegramClient::resendCode()
{
    send(QJsonObject{{"@type"_L1, u"resendAuthenticationCode"_s}}, [this](const QJsonObject &r) {
        if (type(r) == "error"_L1)
            setError(str(r, "message"_L1));
    });
}

void TelegramClient::restartLogin()
{
    // logging out of an unfinished login drops it and asks for a number again
    logOut();
}

void TelegramClient::logOut()
{
    send(QJsonObject{{"@type"_L1, u"logOut"_s}});
}

// --- methods

QJsonValue TelegramClient::replyTo(const QString &id) const
{
    qint64 c = 0, m = 0;
    if (!parseMessageId(id, &c, &m))
        return QJsonValue();
    return QJsonValue(QJsonObject{{"@type"_L1, u"inputMessageReplyToMessage"_s}, {"message_id"_L1, m}});
}

void TelegramClient::sendMedia(qint64 chat, const QVariantMap &params, Reply reply)
{
    const QString path = params.value(u"path"_s).toString();
    const QString mime = QMimeDatabase().mimeTypeForFile(path).name();
    const QJsonObject inputFile{{"@type"_L1, u"inputFileLocal"_s}, {"path"_L1, path}};
    const QJsonObject caption{{"@type"_L1, u"formattedText"_s}, {"text"_L1, params.value(u"caption"_s).toString()}};

    // kind: photo, video, document, animation, audio; newer TDLib wraps the
    // file in inputPhoto & co., older takes it in the message itself
    auto content = [&](const QString &kind, QJsonObject extra = {}) {
        QString cls = kind;
        cls[0] = cls[0].toUpper();
        QJsonObject c{{"@type"_L1, u"inputMessage"_s + cls}, {"caption"_L1, caption}};
        if (m_flatMedia) {
            c.insert(kind, inputFile);
            for (auto it = extra.begin(); it != extra.end(); ++it)
                c.insert(it.key(), it.value());
        } else {
            extra.insert("@type"_L1, u"input"_s + cls);
            extra.insert(kind, inputFile);
            c.insert(kind, extra);
        }
        return c;
    };
    QJsonObject c;
    if (params.value(u"as_document"_s).toBool())
        c = content(u"document"_s);
    else if (mime == "image/gif"_L1)
        c = content(u"animation"_s);
    else if (mime.startsWith("image/"_L1))
        c = content(u"photo"_s);
    else if (mime.startsWith("video/"_L1))
        c = content(u"video"_s, {{"supports_streaming"_L1, true}});
    else if (mime.startsWith("audio/"_L1))
        c = content(u"audio"_s);
    else
        c = content(u"document"_s);

    QJsonObject req{{"@type"_L1, u"sendMessage"_s}, {"chat_id"_L1, chat}, {"input_message_content"_L1, c}};
    const QJsonValue rt = replyTo(params.value(u"reply_to"_s).toString());
    if (!rt.isNull())
        req.insert("reply_to"_L1, rt);
    // the answer waits for the upload: the file must stay until then
    send(req, [this, chat, params, reply](const QJsonObject &r) {
        if (type(r) == "error"_L1) {
            if (!m_flatMedia && str(r, "message"_L1).contains("Unknown class"_L1)) {
                m_flatMedia = true;
                sendMedia(chat, params, reply);
                return;
            }
            reply({}, errorMap(r));
            return;
        }
        m_sending.insert({num(r, "chat_id"_L1), num(r, "id"_L1)}, reply);
    });
}

qint64 TelegramClient::parseChatId(const QString &id)
{
    if (!id.startsWith("tg:"_L1))
        return 0;
    return id.mid(3).section(u'/', 0, 0).toLongLong();
}

bool TelegramClient::parseMessageId(const QString &id, qint64 *chat, qint64 *msg) const
{
    if (!id.startsWith("tg:"_L1) || !id.contains(u'/'))
        return false;
    *chat = id.mid(3).section(u'/', 0, 0).toLongLong();
    *msg = id.section(u'/', 1, 1).toLongLong();
    return *chat != 0 && *msg != 0;
}

double TelegramClient::call(const QString &method, const QVariantMap &params, const QJSValue &callback)
{
    QPointer<TelegramClient> self(this);
    QJSValue cb = callback;
    runMethod(method, params, [self, cb](const QVariantMap &result, const QVariantMap &error) mutable {
        if (!self)
            return;
        QJSEngine *e = self->m_engine;
        if (!error.isEmpty())
            qCWarning(lcTg) << "method failed:" << error.value(u"message"_s).toString();
        if (!cb.isCallable() || !e)
            return;
        cb.call({error.isEmpty() ? e->toScriptValue(result) : QJSValue(QJSValue::NullValue),
                 error.isEmpty() ? QJSValue(QJSValue::NullValue) : e->toScriptValue(error)});
    });
    return 0;
}

void TelegramClient::call(const QString &method, const QVariantMap &params, Reply reply)
{
    runMethod(method, params, std::move(reply));
}

void TelegramClient::runMethod(const QString &method, const QVariantMap &params, Reply reply)
{
    if (!reply)
        reply = [](const QVariantMap &, const QVariantMap &) {};
    if (!isConnected()) {
        reply({}, errorMap(tr("Telegram is not connected")));
        return;
    }
    const qint64 chat = parseChatId(params.value(u"chat_id"_s).toString());
    qint64 mchat = 0, mid = 0;
    parseMessageId(params.value(u"message_id"_s).toString(), &mchat, &mid);
    // the plain answer of TDLib's {"@type":"ok"} or an error
    auto done = [reply](const QJsonObject &r) {
        if (type(r) == "error"_L1)
            reply({}, errorMap(r));
        else
            reply({}, {});
    };
    if (method == "send_text"_L1) {
        QJsonObject req{{"@type"_L1, u"sendMessage"_s}, {"chat_id"_L1, chat},
                        {"input_message_content"_L1,
                         QJsonObject{{"@type"_L1, u"inputMessageText"_s},
                                     {"text"_L1, QJsonObject{{"@type"_L1, u"formattedText"_s},
                                                             {"text"_L1, params.value(u"text"_s).toString()}}}}}};
        const QJsonValue rt = replyTo(params.value(u"reply_to"_s).toString());
        if (!rt.isNull())
            req.insert("reply_to"_L1, rt);
        send(req, [reply](const QJsonObject &r) {
            if (type(r) == "error"_L1)
                reply({}, errorMap(r));
            else
                reply({{u"message_id"_s, messageKey(num(r, "chat_id"_L1), num(r, "id"_L1))}}, {});
        });
    } else if (method == "send_media"_L1) {
        sendMedia(chat, params, reply);
    } else if (method == "chat_mark_read"_L1) {
        const QJsonObject c = m_chats.value(chat);
        qint64 upTo = mid;
        qint64 dummy = 0;
        if (!upTo)
            parseMessageId(params.value(u"up_to_message_id"_s).toString(), &dummy, &upTo);
        if (!upTo)
            upTo = num(obj(c, "last_message"_L1), "id"_L1);
        if (c.value("is_marked_as_unread"_L1).toBool())
            send(QJsonObject{{"@type"_L1, u"toggleChatIsMarkedAsUnread"_s}, {"chat_id"_L1, chat},
                             {"is_marked_as_unread"_L1, false}});
        if (!upTo) {
            reply({}, {});
            return;
        }
        send(QJsonObject{{"@type"_L1, u"viewMessages"_s}, {"chat_id"_L1, chat},
                         {"message_ids"_L1, QJsonArray{upTo}}, {"force_read"_L1, true}},
             done);
    } else if (method == "chat_typing"_L1) {
        QString action = u"chatActionCancel"_s;
        if (params.value(u"recording"_s).toBool())
            action = u"chatActionRecordingVoiceNote"_s;
        else if (params.value(u"composing"_s).toBool())
            action = u"chatActionTyping"_s;
        send(QJsonObject{{"@type"_L1, u"sendChatAction"_s}, {"chat_id"_L1, chat},
                         {"action"_L1, QJsonObject{{"@type"_L1, action}}}},
             done);
    } else if (method == "media_download"_L1 || method == "media_stream"_L1) {
        const QJsonObject f = mainFile(obj(findMessage(mchat, mid), "content"_L1));
        if (f.isEmpty()) {
            reply({}, errorMap(tr("This message has no file")));
            return;
        }
        m_fileMessages[f.value("id"_L1).toInt()].insert({mchat, mid});
        send(QJsonObject{{"@type"_L1, u"downloadFile"_s}, {"file_id"_L1, f.value("id"_L1).toInt()},
                         {"priority"_L1, 32}, {"offset"_L1, 0}, {"limit"_L1, 0}, {"synchronous"_L1, false}},
             [reply](const QJsonObject &r) {
                 if (type(r) == "error"_L1)
                     reply({}, errorMap(r));
                 else
                     reply({}, {});
             });
    } else if (method == "message_react"_L1) {
        const QString emoji = params.value(u"emoji"_s).toString();
        if (emoji.isEmpty()) {
            // take back mine
            const QJsonArray rs = obj(obj(findMessage(mchat, mid), "interaction_info"_L1), "reactions"_L1)
                                      .value("reactions"_L1).toArray();
            bool any = false;
            for (const QJsonValue &v : rs) {
                const QJsonObject r = v.toObject();
                if (!r.value("is_chosen"_L1).toBool())
                    continue;
                any = true;
                send(QJsonObject{{"@type"_L1, u"removeMessageReaction"_s}, {"chat_id"_L1, mchat},
                                 {"message_id"_L1, mid}, {"reaction_type"_L1, obj(r, "type"_L1)}});
            }
            Q_UNUSED(any)
            reply({}, {});
            return;
        }
        send(QJsonObject{{"@type"_L1, u"addMessageReaction"_s}, {"chat_id"_L1, mchat}, {"message_id"_L1, mid},
                         {"reaction_type"_L1, QJsonObject{{"@type"_L1, u"reactionTypeEmoji"_s}, {"emoji"_L1, emoji}}},
                         {"is_big"_L1, false}, {"update_recent_reactions"_L1, true}},
             done);
    } else if (method == "message_edit"_L1) {
        send(QJsonObject{{"@type"_L1, u"editMessageText"_s}, {"chat_id"_L1, mchat}, {"message_id"_L1, mid},
                         {"input_message_content"_L1,
                          QJsonObject{{"@type"_L1, u"inputMessageText"_s},
                                      {"text"_L1, QJsonObject{{"@type"_L1, u"formattedText"_s},
                                                              {"text"_L1, params.value(u"text"_s).toString()}}}}}},
             done);
    } else if (method == "send_cancel"_L1) {
        // deleting a message still being sent stops the send (and its upload)
        QJsonObject m;
        for (const Sub &s : std::as_const(m_subs))
            if (s.kind == "messages"_L1 && s.chatId == mchat && s.messages.contains(mid))
                m = s.messages.value(mid);
        if (!m.isEmpty() && !m.contains("sending_state"_L1)) {
            reply({}, {{u"code"_s, u"ERROR_CODE_REJECTED"_s}, {u"message"_s, tr("The message has already gone out")}});
            return;
        }
        send(QJsonObject{{"@type"_L1, u"deleteMessages"_s}, {"chat_id"_L1, mchat},
                         {"message_ids"_L1, QJsonArray{mid}}, {"revoke"_L1, false}},
             done);
    } else if (method == "message_revoke"_L1 || method == "message_delete"_L1) {
        send(QJsonObject{{"@type"_L1, u"deleteMessages"_s}, {"chat_id"_L1, mchat},
                         {"message_ids"_L1, QJsonArray{mid}}, {"revoke"_L1, method == "message_revoke"_L1}},
             done);
    } else if (method == "emoji_click"_L1) {
        // TDLib tells the other side; the answer is the effect to play over
        // the chat, or a 404 when the emoji itself should just play again
        const QString key = messageKey(mchat, mid);
        send(QJsonObject{{"@type"_L1, u"clickAnimatedEmojiMessage"_s}, {"chat_id"_L1, mchat}, {"message_id"_L1, mid}},
             [this, reply, key](const QJsonObject &r) {
                 const bool effect = type(r) == "sticker"_L1;
                 if (effect)
                     playEffect(key, r);
                 reply({{u"effect"_s, effect}}, {});
             });
    } else if (method == "message_mark_played"_L1) {
        send(QJsonObject{{"@type"_L1, u"openMessageContent"_s}, {"chat_id"_L1, mchat}, {"message_id"_L1, mid}}, done);
    } else if (method == "chat_pin"_L1) {
        send(QJsonObject{{"@type"_L1, u"toggleChatIsPinned"_s}, {"chat_list"_L1, listObject(u"chatListMain"_s)},
                         {"chat_id"_L1, chat}, {"is_pinned"_L1, params.value(u"pinned"_s).toBool()}},
             done);
    } else if (method == "chat_mute"_L1) {
        QJsonObject ns = obj(m_chats.value(chat), "notification_settings"_L1);
        ns.insert("@type"_L1, u"chatNotificationSettings"_s);
        ns.insert("use_default_mute_for"_L1, false);
        ns.insert("mute_for"_L1, params.value(u"muted"_s).toBool() ? 366 * 24 * 3600 * 10 : 0);
        send(QJsonObject{{"@type"_L1, u"setChatNotificationSettings"_s}, {"chat_id"_L1, chat},
                         {"notification_settings"_L1, ns}},
             done);
    } else if (method == "chat_archive"_L1) {
        send(QJsonObject{{"@type"_L1, u"addChatToList"_s}, {"chat_id"_L1, chat},
                         {"chat_list"_L1, listObject(params.value(u"archived"_s).toBool() ? u"chatListArchive"_s
                                                                                         : u"chatListMain"_s)}},
             done);
    } else if (method == "contacts_search"_L1) {
        // people to start a chat with: the contacts (all of them for an
        // empty query), plus a public @username and a phone number, if the
        // query looks like one
        const QString q = params.value(u"query"_s).toString().trimmed();
        auto out = std::make_shared<QVariantList>();
        auto seen = std::make_shared<QSet<QString>>();
        auto add = [out, seen](const QVariantMap &m) {
            const QString key = m.value(u"kind"_s).toString() + m.value(u"id"_s).toString();
            if (!seen->contains(key)) {
                seen->insert(key);
                out->append(m);
            }
        };
        static const QRegularExpression userRe(u"^@?([A-Za-z][A-Za-z0-9_]{3,31})$"_s);
        const QRegularExpressionMatch um = userRe.match(q);
        const QString username = um.hasMatch() ? um.captured(1) : QString();
        QString digits = q;
        digits.remove(QRegularExpression(u"[\\s()+-]"_s));
        const QString phone = digits.size() >= 7 && digits.size() <= 15 && digits.toLongLong() > 0 ? digits : QString();

        auto finish = [out, reply] { reply({{u"results"_s, *out}}, {}); };
        auto byPhone = [this, phone, add, finish] {
            if (phone.isEmpty()) {
                finish();
                return;
            }
            send(QJsonObject{{"@type"_L1, u"searchUserByPhoneNumber"_s}, {"phone_number"_L1, phone}, {"only_local"_L1, false}},
                 [this, add, finish](const QJsonObject &r) {
                     if (type(r) == "user"_L1) {
                         putUser(r);
                         add(userResult(num(r, "id"_L1)));
                     }
                     finish();
                 });
        };
        auto byUsername = [this, username, add, byPhone] {
            if (username.isEmpty()) {
                byPhone();
                return;
            }
            send(QJsonObject{{"@type"_L1, u"searchPublicChat"_s}, {"username"_L1, username}},
                 [this, add, byPhone](const QJsonObject &r) {
                     if (type(r) == "chat"_L1) {
                         putChat(r);
                         const QString t = type(obj(r, "type"_L1));
                         if (t == "chatTypePrivate"_L1) {
                             add(userResult(num(obj(r, "type"_L1), "user_id"_L1)));
                         } else {
                             const QJsonArray names = obj(r, "usernames"_L1).value("active_usernames"_L1).toArray();
                             add({{u"kind"_s, u"chat"_s}, {u"id"_s, chatKey(num(r, "id"_L1))},
                                  {u"name"_s, str(r, "title"_L1)},
                                  {u"detail"_s, names.isEmpty() ? QString() : u'@' + names.first().toString()},
                                  {u"avatar_path"_s, avatarOfChat(r)}});
                         }
                     }
                     byPhone();
                 });
        };
        QJsonObject contacts = q.isEmpty() ? QJsonObject{{"@type"_L1, u"getContacts"_s}}
                                           : QJsonObject{{"@type"_L1, u"searchContacts"_s}, {"query"_L1, q}, {"limit"_L1, 50}};
        send(contacts, [this, add, byUsername](const QJsonObject &r) {
            if (type(r) == "users"_L1) {
                QList<QVariantMap> people;
                const QJsonArray ids = r.value("user_ids"_L1).toArray();
                for (const QJsonValue &v : ids)
                    people << userResult(num(v));
                std::sort(people.begin(), people.end(), [](const QVariantMap &a, const QVariantMap &b) {
                    return QString::localeAwareCompare(a.value(u"name"_s).toString(), b.value(u"name"_s).toString()) < 0;
                });
                for (const QVariantMap &m : std::as_const(people))
                    add(m);
            }
            byUsername();
        });
    } else if (method == "chat_ensure_direct"_L1) {
        // the private chat with somebody (made if there is none; nothing
        // is sent until you write)
        const qint64 user = params.value(u"user_id"_s).toString().toLongLong();
        if (!user) {
            reply({}, errorMap(tr("No such person")));
            return;
        }
        send(QJsonObject{{"@type"_L1, u"createPrivateChat"_s}, {"user_id"_L1, user}, {"force"_L1, false}},
             [this, reply](const QJsonObject &r) {
                 if (type(r) == "error"_L1) {
                     reply({}, errorMap(r));
                     return;
                 }
                 putChat(r);
                 reply({{u"chat_id"_s, chatKey(num(r, "id"_L1))}}, {});
             });
    } else if (method == "search_chats"_L1) {
        const int limit = std::max(1, params.value(u"limit"_s).toInt());
        send(QJsonObject{{"@type"_L1, u"searchChats"_s}, {"query"_L1, params.value(u"query"_s).toString()},
                         {"limit"_L1, limit}},
             [this, reply](const QJsonObject &r) {
                 if (type(r) == "error"_L1) {
                     reply({}, errorMap(r));
                     return;
                 }
                 QVariantList chats;
                 const QJsonArray ids = r.value("chat_ids"_L1).toArray();
                 for (const QJsonValue &v : ids) {
                     const QJsonObject c = m_chats.value(num(v));
                     if (c.isEmpty())
                         continue;
                     v2::ChatRow row;
                     fillChat(c, &row);
                     QVariantMap map;
                     // the same shape a View row has
                     map = pb::toVariant(row);
                     chats << map;
                 }
                 reply({{u"chats"_s, chats}}, {});
             });
    } else if (method == "session_update"_L1 || method == "chat_request_older"_L1 || method == "daemon_reconnect"_L1) {
        reply({}, {});
    } else {
        reply({}, errorMap(tr("Not available for Telegram yet: %1").arg(method)));
    }
}
