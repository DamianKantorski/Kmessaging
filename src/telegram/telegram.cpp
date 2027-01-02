#include "telegram_p.h"

#include "accountdirs.h"
#include "keywallet.h"
#include "migrations.h"

#include <QThreadPool>

Q_LOGGING_CATEGORY(lcTg, "kmessaging.telegram", QtInfoMsg)

namespace {
TelegramClient *s_instance = nullptr;
bool s_leftRunning = false;
// closing writes the database out; a slow disk may take a while
constexpr int kCloseMs = 10 * 1000;
}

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
        const qint64 until = m_until;
        if (until && QDateTime::currentMSecsSinceEpoch() > until)
            break;
        std::lock_guard lock(g_receiveLock);
        const char *r = td_receive(until ? 0.1 : 1.0);
        if (!r)
            continue;
        const QByteArray json(r); // copied before the lock goes
        // by this TDLib has let go of the client, and of its threads with
        // it: only receiving it does that
        if (until && json.contains("\"authorizationStateClosed\"")) {
            m_closed = true;
            break;
        }
        Q_EMIT received(json);
    }
    g_receivers.fetch_sub(1);
}

bool TdReceiver::drain(int ms)
{
    m_until = QDateTime::currentMSecsSinceEpoch() + ms;
    if (!wait(ms + 2000)) // (a receive that began before takes a second more)
        stop();
    return m_closed;
}

TelegramClient::TelegramClient(QObject *parent)
    : Service(parent)
{
    s_instance = this;
    m_dir = accountdirs::telegram();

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

    if (KeyWallet *w = KeyWallet::instance())
        connect(w, &KeyWallet::enabledChanged, this, &TelegramClient::applyKeyPolicy);

    // an account from before: come up by ourselves, as WhatsApp does
    if (hasDatabase())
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

bool TelegramClient::leftRunning()
{
    return s_leftRunning;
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

// The day of the TDLib commit the packages are built with, as a number: which
// of two TDLibs is newer (tools/update-protocols.sh changes it with the
// commit). The newest one that had the database is kept beside it.
static constexpr int kTdlibDay = 20261221;

dbcopies::Database TelegramClient::database() const
{
    // (without the day: 0.6.3 and older, all from before it)
    return {m_dir, {u"db"_s}, u"db/td.binlog"_s, u"tdlib-day"_s, kTdlibDay, 20260101};
}

bool TelegramClient::databaseReady()
{
    const dbcopies::Database db = database();
    if (dbcopies::state(db) == dbcopies::State::CutShort) {
        qCWarning(lcTg) << "changing the database did not end last time: back to its copy";
        const QString error = dbcopies::undo(db);
        setError(!error.isEmpty() ? error
                                  : tr("Telegram's database could not be changed for this version. It is as it was before."));
        setAuth(u"migrate"_s);
        return false;
    }
    switch (dbcopies::state(db)) {
    case dbcopies::State::Newer:
        // the development version's, or an update taken back: TDLib would
        // end the whole app on it
        qCWarning(lcTg) << "the database is from a newer TDLib than" << kTdlibDay << "- not opened";
        setAuth(u"newer"_s);
        return false;
    case dbcopies::State::Older:
        if (m_migrate)
            return true;
        if (Migrations::asks() || dbcopies::failedBefore(db))
            setAuth(u"migrate"_s);
        else
            migrate();
        return false;
    default:
        dbcopies::prune(db);
        return true;
    }
}

void TelegramClient::migrate(bool copy)
{
    if (m_client || m_auth == "migrating"_L1)
        return;
    setError({});
    if (dbcopies::state(database()) == dbcopies::State::CutShort) {
        // the copy could not be brought back: once more
        start();
        return;
    }
    if (!copy) {
        dbcopies::removeCopies(database());
        m_migrate = true;
        open();
        return;
    }
    setAuth(u"migrating"_s);
    // a big one takes a while
    QThreadPool::globalInstance()->start([self = QPointer(this), db = database()] {
        const QString error = dbcopies::save(db);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, error] {
            if (!self)
                return;
            if (!error.isEmpty()) {
                self->setError(error);
                self->setAuth(u"migrate"_s);
                return;
            }
            self->m_migrate = true;
            self->open();
        }, Qt::QueuedConnection);
    });
}

void TelegramClient::goBack()
{
    if (m_client || m_auth != "newer"_L1)
        return;
    const QString error = dbcopies::goBack(database());
    setError(error);
    if (error.isEmpty())
        start();
}

void TelegramClient::start()
{
    if (m_client || m_auth == "migrating"_L1 || !databaseReady())
        return;
    open();
}

void TelegramClient::open()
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
            if (!m_client) {
                // none open (logged out): nothing to wait for
                m_receiver->stop();
                m_receiver->wait(3000);
                return;
            }
            send(QJsonObject{{"@type"_L1, u"close"_s}});
            s_leftRunning = !m_receiver->drain(kCloseMs);
            if (s_leftRunning)
                qCWarning(lcTg) << "TDLib did not close in time";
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
        // (none: TDLib leaves the field out)
        if (t == "updateChatBlockList"_L1 && !u.contains("block_list"_L1))
            it->remove("block_list"_L1);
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
        // what answers them showed them
        for (const QJsonValue &v : ids) {
            m_quoted.remove({chat, num(v)});
            refreshMessage(chat, num(v));
        }
    }
}

// --- caches

void TelegramClient::setBusy(bool b)
{
    if (m_busy == b)
        return;
    m_busy = b;
    Q_EMIT busyChanged();
}

QString TelegramClient::memoryCounts() const
{
    qsizetype window = 0, refs = 0;
    for (const Sub &s : m_subs)
        window += s.messages.size();
    for (const auto &r : m_fileMessages)
        refs += r.size();
    return u"%1 chats, %2 people, %3 files, %4 messages of files, %5 quoted, %6 in %7 views"_s.arg(m_chats.size())
        .arg(m_users.size())
        .arg(m_files.size())
        .arg(refs)
        .arg(m_quoted.size())
        .arg(window)
        .arg(m_subs.size());
}
