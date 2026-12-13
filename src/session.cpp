// libsession's headers first: Qt's keyword macros (emit, signals) must not
// meet them
#ifdef KMESSAGING_SESSION
#include <session/client.hpp>
#include <session/network/network_opt.hpp>
#include <session/network/session_network.hpp>
#include <session/logging.hpp>
#endif

#include "session.h"

#include "pbconvert.h"
#include "view.h"
#include "whatevr/v2/frame.pb.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QLoggingCategory>
#include <QMimeDatabase>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QCryptographicHash>
#include <QImage>

#include <algorithm>

Q_LOGGING_CATEGORY(lcSession, "kmessaging.session", QtInfoMsg)
// libsession's own log (its network, its database): warnings, everything
// with QT_LOGGING_RULES="kmessaging.session.lib.debug=true"
Q_LOGGING_CATEGORY(lcSessionLib, "kmessaging.session.lib", QtInfoMsg)

namespace v2 = whatevr::v2;
using namespace Qt::StringLiterals;

namespace {

SessionClient *s_instance = nullptr;

std::string sd(const QString &q)
{
    const QByteArray b = q.toUtf8();
    return std::string(b.constData(), size_t(b.size()));
}

std::string be64(quint64 v)
{
    std::string s(8, '\0');
    for (int i = 7; i >= 0; --i, v >>= 8)
        s[size_t(i)] = char(v & 0xff);
    return s;
}

QVariantMap errorMap(const QString &message, const QString &code = u"ERROR_CODE_INTERNAL"_s)
{
    return {{u"code"_s, code}, {u"message"_s, message}};
}

QString chatKey(const QString &convo)
{
    return u"se:"_s + convo;
}

// "se:<convo>" or "se:<convo>/<message>": the conversation's id string
QString convoOf(const QString &id)
{
    if (!id.startsWith("se:"_L1))
        return {};
    const qsizetype slash = id.indexOf(u'/', 3);
    return slash < 0 ? id.mid(3) : id.mid(3, slash - 3);
}

// the message's local id, or -1
qint64 messageOf(const QString &id)
{
    const qsizetype slash = id.lastIndexOf(u'/');
    if (!id.startsWith("se:"_L1) || slash < 0)
        return -1;
    bool ok = false;
    const qint64 n = id.mid(slash + 1).toLongLong(&ok);
    return ok ? n : -1;
}

// "05ab12…ef34" for an account with no name yet
QString shortId(const QString &hex)
{
    return hex.size() > 12 ? hex.left(6) + u'…' + hex.right(4) : hex;
}

} // namespace

#ifdef KMESSAGING_SESSION

namespace sc = session::client;

namespace {

QString qs(std::string_view s)
{
    return QString::fromUtf8(s.data(), qsizetype(s.size()));
}

template <size_t N>
QString hex(const std::array<std::byte, N> &b)
{
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(b.data()), qsizetype(N)).toHex());
}

template <size_t N>
QString hex(std::span<const std::byte, N> b)
{
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(b.data()), qsizetype(b.size())).toHex());
}

qint64 msOf(session::sys_ms t)
{
    return qint64(t.time_since_epoch().count());
}

QString errorText(const session::Error &e)
{
    return qs(e.message);
}

} // namespace

struct SessionClient::Impl {
    std::unique_ptr<sc::Client> client;
    // the conversation list and the message requests, by id string
    std::map<QString, sc::AnyConversation> convos;
    // downloads under way, by "<message>/<index>"
    QSet<QString> fetching;
    // profile pictures asked for (or given up on), by their file
    QSet<QString> pictures;
    QString filesDir;

    // a picture's file: the conversation, and its url (a new picture, a new file)
    QString picturePath(const QString &convo, const std::string &url) const
    {
        const QByteArray h = QCryptographicHash::hash(QByteArray::fromStdString(url), QCryptographicHash::Sha1).toHex();
        return filesDir + u"/picture-"_s + convo + u'-' + QString::fromLatin1(h.left(12)) + u".png"_s;
    }

    QString convoName(const QString &convo) const
    {
        const auto it = convos.find(convo);
        if (it == convos.end() || it->second.display_name().empty())
            return shortId(convo);
        return qs(it->second.display_name());
    }

    // where an attachment is kept once fetched
    QString filePath(qint64 message, const sc::Attachment &a) const
    {
        QString name = a.filename ? qs(*a.filename) : QString();
        name.remove(QRegularExpression(u"[/\\\\]"_s));
        if (name.isEmpty()) {
            const QMimeType t = QMimeDatabase().mimeTypeForName(a.content_type ? qs(*a.content_type) : QString());
            name = u"file"_s + (t.isValid() && !t.preferredSuffix().isEmpty() ? u'.' + t.preferredSuffix() : QString());
        }
        return filesDir + u'/' + QString::number(message) + u'-' + QString::number(a.index) + u'-' + name;
    }
};

#else

struct SessionClient::Impl {
};

#endif

// ---------------------------------------------------------------- life

SessionClient::SessionClient(QObject *parent)
    : Service(parent)
    , d(std::make_unique<Impl>())
{
    s_instance = this;
    qCDebug(lcSession) << "client" << this;
    m_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/session"_s;
#ifdef KMESSAGING_SESSION
    d->filesDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/session-files"_s;
    // after the event loop starts: opening runs the database's migrations
    QTimer::singleShot(0, this, &SessionClient::openClient);
#endif
}

SessionClient::~SessionClient()
{
    closeClient();
    if (s_instance == this)
        s_instance = nullptr;
}

SessionClient *SessionClient::create(QQmlEngine *, QJSEngine *)
{
    auto *c = s_instance ? s_instance : new SessionClient(nullptr);
    QQmlEngine::setObjectOwnership(c, QQmlEngine::CppOwnership);
    return c;
}

SessionClient *SessionClient::instance()
{
    return s_instance;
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
    // what libsession's client has today: text, files, replies, deleting
    static const QStringList features{u"media"_s, u"reply"_s, u"delete_for_me"_s, u"delete_for_everyone"_s,
                                      u"forward"_s, u"pin"_s, u"mute"_s, u"mark_unread"_s};
    return features.contains(feature);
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

#ifdef KMESSAGING_SESSION

// the database's key: 32 random bytes in a file only we read, made once
static QByteArray databaseKey(const QString &dir)
{
    QFile f(dir + u"/database.key"_s);
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray k = f.readAll();
        if (k.size() == 32)
            return k;
    }
    QByteArray k(32, '\0');
    QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(k.data()),
                                         reinterpret_cast<quint32 *>(k.data() + k.size()));
    QFile out(dir + u"/database.key"_s);
    if (out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        out.write(k);
    }
    return k;
}

void SessionClient::openClient()
{
    if (d->client)
        return;
    static bool logging = false;
    if (!logging) {
        logging = true;
        // from libsession's threads: Qt's logging takes it from any
        session::add_logger([](std::string_view msg, std::string_view cat, session::LogLevel level) {
            const QString line = qs(cat) + u": "_s + qs(msg).trimmed();
            if (level >= session::LogLevel::warn)
                qCWarning(lcSessionLib).noquote() << line;
            else if (level >= session::LogLevel::info)
                qCInfo(lcSessionLib).noquote() << line;
            else
                qCDebug(lcSessionLib).noquote() << line;
        });
        session::logger_reset_level(lcSessionLib().isDebugEnabled() ? session::LogLevel::debug
                                                                    : session::LogLevel::warn);
    }
    QDir().mkpath(m_dir);
    QFile::setPermissions(m_dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QDir().mkpath(d->filesDir);
    const QByteArray key = databaseKey(m_dir);

    QPointer<SessionClient> self(this);
    // every handler on our thread: libsession runs them through this
    sc::dispatcher dispatch = [self](std::function<void()> f) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, f = std::move(f)] {
            if (self)
                f();
        }, Qt::QueuedConnection);
    };

    auto putConvo = [this](sc::AnyConversation &&c) {
        const QString id = qs(c.id().to_string());
        d->convos.insert_or_assign(id, std::move(c));
        for (Sub &s : m_subs) {
            if (s.kind == "chats"_L1 && m_chatsLoaded)
                fullChats(s);
            else if (s.kind == "chat"_L1 && s.chat == id)
                sendChat(s);
        }
        recountUnread();
    };
    auto putMessages = [this](std::vector<sc::Message> &&msgs, bool added) {
        for (const sc::Message &m : msgs) {
            const QString convo = qs(m.conversation.to_string());
            for (Sub &s : m_subs) {
                if (s.kind != "messages"_L1 || s.chat != convo)
                    continue;
                v2::ViewUpdate u;
                auto *up = u.add_changes()->mutable_upsert();
                up->set_id(sd(chatKey(convo) + u'/' + QString::number(m.id)));
                up->set_sort(be64(quint64(msOf(m.timestamp))) + be64(quint64(m.id)));
                fillMessage(&m, up->mutable_message());
                emitUpdate(s, u);
            }
            // a popup for what has just come in
            if (added && !m.outgoing && !m.deleted && !m_notified.contains(m.id)
                && msOf(m.timestamp) > QDateTime::currentMSecsSinceEpoch() - 5 * 60 * 1000) {
                m_notified.insert(m.id);
                notify(&m);
            }
        }
    };

    sc::callbacks cbs;
    cbs.conversation_added = [putConvo](sc::AnyConversation &&c) mutable { putConvo(std::move(c)); };
    cbs.conversation_updated = [putConvo](sc::AnyConversation &&c) mutable { putConvo(std::move(c)); };
    cbs.conversation_removed = [this](sc::ConversationId &&id) {
        d->convos.erase(qs(id.to_string()));
        for (Sub &s : m_subs)
            if (s.kind == "chats"_L1 && m_chatsLoaded)
                fullChats(s);
        recountUnread();
    };
    auto replaceList = [this](std::vector<sc::AnyConversation> &&list, bool requests) {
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
        for (Sub &s : m_subs)
            if (s.kind == "chats"_L1 && m_chatsLoaded)
                fullChats(s);
        recountUnread();
    };
    cbs.conversation_list_replaced = [replaceList](std::vector<sc::AnyConversation> &&l) mutable {
        replaceList(std::move(l), false);
    };
    cbs.request_list_replaced = [replaceList](std::vector<sc::AnyConversation> &&l) mutable {
        replaceList(std::move(l), true);
    };
    cbs.messages_added = [putMessages](std::vector<sc::Message> &&m) mutable { putMessages(std::move(m), true); };
    cbs.messages_updated = [putMessages](std::vector<sc::Message> &&m) mutable { putMessages(std::move(m), false); };
    cbs.history_replaced = [this](sc::ConversationId &&id) {
        const QString convo = qs(id.to_string());
        for (Sub &s : m_subs)
            if (s.kind == "messages"_L1 && s.chat == convo)
                fetchHistory(s.id, int(s.limit), false);
    };

    try {
        const auto *k = reinterpret_cast<const std::byte *>(key.constData());
        d->client = std::make_unique<sc::Client>(
            std::filesystem::path(sd(m_dir + u"/session.db"_s)), std::move(cbs), std::move(dispatch),
            session::sqlite::raw_key{std::span<const std::byte, 32>(k, 32)}, session::core::defer_account{});
    } catch (const std::exception &e) {
        qCWarning(lcSession) << "cannot open the account:" << e.what();
        setError(tr("Session's database could not be opened: %1").arg(QString::fromUtf8(e.what())));
        return;
    }
    d->client->set_cache_dir(std::filesystem::path(sd(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                                                       + u"/session-cache"_s)));
    if (d->client->core.globals.have_account())
        accountReady();
}

void SessionClient::closeClient()
{
    // libsession stops its loops and drops what it was doing
    d->client.reset();
    d->convos.clear();
    d->fetching.clear();
    m_chatsLoaded = false;
}

void SessionClient::accountReady()
{
    auto &core = d->client->core;
    m_sessionId = qs(core.globals.session_id_hex());
    qCInfo(lcSession) << "account" << m_sessionId;
    try {
        namespace opt = session::network::opt;
        const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/session-network"_s;
        QDir().mkpath(cache);
        // mainnet with its seed nodes: without them nothing is ever found
        auto &net = core.make_network(opt::netid::mainnet(),
                                      opt::cache_directory{std::filesystem::path(sd(cache))});
        QPointer<SessionClient> self(this);
        net.on_status_changed = [self](session::network::ConnectionStatus st) {
            QMetaObject::invokeMethod(QCoreApplication::instance(), [self, st] {
                if (!self)
                    return;
                static const char *names[] = {"unknown", "connecting", "connected", "disconnected"};
                qCInfo(lcSession) << "network:" << names[std::clamp(int(st), 0, 3)];
                self->setOnline(st == session::network::ConnectionStatus::connected);
            }, Qt::QueuedConnection);
        };
    } catch (const std::exception &e) {
        qCWarning(lcSession) << "no network:" << e.what();
        setError(tr("Session's network could not be started: %1").arg(QString::fromUtf8(e.what())));
    }

    d->client->display_name([this](session::Expected<std::string> n) {
        if (n && qs(*n) != m_displayName) {
            m_displayName = qs(*n);
            Q_EMIT displayNameChanged();
        }
    });
    // both lists, then the views
    d->client->conversations([this](session::Expected<std::vector<sc::AnyConversation>> list) {
        qCDebug(lcSession) << "conversations:" << (list ? int(list->size()) : -1);
        if (!list) {
            setError(errorText(list.error()));
            return;
        }
        for (auto &c : *list) {
            const QString id = qs(c.id().to_string());
            d->convos.insert_or_assign(id, std::move(c));
        }
        d->client->message_requests([this](session::Expected<std::vector<sc::AnyConversation>> reqs) {
            if (reqs)
                for (auto &c : *reqs) {
                    const QString id = qs(c.id().to_string());
                    d->convos.insert_or_assign(id, std::move(c));
                }
            m_chatsLoaded = true;
            for (Sub &s : m_subs) {
                if (s.kind == "chats"_L1)
                    fullChats(s);
                else if (s.kind == "chat"_L1)
                    sendChat(s);
            }
            recountUnread();
        });
    });

    m_ready = true;
    setBusy(false);
    setError({});
    Q_EMIT readyChanged();
    Q_EMIT serviceConnectedChanged();
    for (Sub &s : m_subs)
        if (s.kind == "self"_L1)
            sendSelf(s);
}

void SessionClient::createAccount(const QString &displayName)
{
    if (!d->client || m_ready || m_busy)
        return;
    setBusy(true);
    setError({});
    const QString name = displayName.trimmed();
    d->client->core.globals.create_account([this, name](session::Expected<void> r) {
        if (!r) {
            setBusy(false);
            setError(errorText(r.error()));
            return;
        }
        accountReady();
        if (!name.isEmpty())
            setDisplayName(name);
    });
}

void SessionClient::restoreAccount(const QString &words)
{
    if (!d->client || m_ready || m_busy)
        return;
    const QStringList list = words.simplified().toLower().split(u' ', Qt::SkipEmptyParts);
    std::vector<std::string> storage;
    for (const QString &w : list)
        storage.push_back(sd(w));
    std::vector<std::string_view> views(storage.begin(), storage.end());
    std::optional<session::core::predefined_seed> seed;
    try {
        seed.emplace(std::span<const std::string_view>(views));
    } catch (const std::exception &) {
        setError(tr("That is not a recovery password: it is 13 words, as Session shows them"));
        return;
    }
    setBusy(true);
    setError({});
    d->client->core.globals.restore_account(std::move(*seed), [this](session::Expected<void> r) {
        if (!r) {
            setBusy(false);
            setError(errorText(r.error()));
            return;
        }
        accountReady();
    });
}

QString SessionClient::recoveryPassword()
{
    if (!d->client || !m_ready)
        return {};
    try {
        auto m = d->client->core.globals.seed_mnemonic();
        QStringList words;
        for (std::string_view w : m.open())
            words << qs(w);
        return words.join(u' ');
    } catch (const std::exception &e) {
        qCWarning(lcSession) << "no recovery password:" << e.what();
        return {};
    }
}

void SessionClient::setDisplayName(const QString &name)
{
    if (!d->client || !m_ready)
        return;
    d->client->set_display_name(sd(name.trimmed()), [this, name](session::Expected<void> r) {
        if (!r) {
            setError(errorText(r.error()));
            return;
        }
        m_displayName = name.trimmed();
        Q_EMIT displayNameChanged();
        for (Sub &s : m_subs)
            if (s.kind == "self"_L1)
                sendSelf(s);
    });
}

void SessionClient::logout()
{
    closeClient();
    // the database and what came with it; the files fetched for it too
    QDir(m_dir).removeRecursively();
    QDir(d->filesDir).removeRecursively();
    QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/session-cache"_s).removeRecursively();
    m_ready = false;
    m_sessionId.clear();
    m_displayName.clear();
    m_notified.clear();
    setOnline(false);
    Q_EMIT readyChanged();
    Q_EMIT serviceConnectedChanged();
    Q_EMIT displayNameChanged();
    for (Sub &s : m_subs) {
        v2::ViewUpdate u;
        u.set_reset(true);
        u.mutable_ready();
        emitUpdate(s, u);
    }
    recountUnread();
    openClient();
}

void SessionClient::recountUnread()
{
    int n = 0;
    for (const auto &[id, c] : d->convos) {
        const bool muted = c.mute_until() > std::chrono::system_clock::now()
            || c.notifications() == session::config::notify_mode::disabled;
        if (!muted)
            n += c.unread() + (c.marked_unread() && c.unread() == 0 ? 1 : 0);
    }
    if (n != m_unread) {
        m_unread = n;
        Q_EMIT unreadChanged();
    }
}

// ---------------------------------------------------------------- rows

static QString previewOf(const sc::MessagePreview &p)
{
    if (p.voice_message)
        return SessionClient::tr("🎤 Voice message");
    if (!p.body.empty())
        return qs(p.body);
    if (p.all_images)
        return p.filenames.size() > 1 ? SessionClient::tr("📷 %n photo(s)", "", int(p.filenames.size()))
                                      : SessionClient::tr("📷 Photo");
    if (!p.filenames.empty())
        return u"📄 "_s + qs(p.filenames.front());
    return {};
}

void SessionClient::fillChat(const void *convo, v2::ChatRow *row) const
{
    const auto &c = *static_cast<const sc::AnyConversation *>(convo);
    const QString id = qs(c.id().to_string());
    row->set_id(sd(chatKey(id)));
    row->set_avatar_path(sd(pictureOf(id)));
    if (id == m_sessionId)
        row->set_name(sd(tr("Note to Self")));
    else
        row->set_name(sd(c.display_name().empty() ? shortId(id) : qs(c.display_name())));
    if (c.dm()) {
        row->set_type(v2::CHAT_TYPE_DIRECT);
    } else {
        row->set_type(c.group() ? v2::CHAT_TYPE_GROUP : v2::CHAT_TYPE_COMMUNITY);
        // groups and communities come later: shown, not written to
        row->set_read_only(true);
    }
    if (const auto &p = c.last_preview()) {
        auto *pv = row->mutable_preview();
        pv->set_text(sd(previewOf(*p).left(200)));
        pv->set_from_me(p->outgoing);
    }
    row->set_last_ms(msOf(std::chrono::time_point_cast<std::chrono::milliseconds>(c.last_activity())));
    row->set_unread(uint(std::max(0, c.unread())));
    row->set_marked_unread(c.marked_unread());
    row->set_pinned(c.priority() > 0);
    const qint64 muteEnd = qint64(c.mute_until().time_since_epoch().count()) * 1000;
    const bool disabled = c.notifications() == session::config::notify_mode::disabled;
    row->set_muted(disabled || muteEnd > QDateTime::currentMSecsSinceEpoch());
    if (row->muted() && !disabled)
        row->set_mute_end_ms(muteEnd);
    row->set_ephemeral_secs(uint(c.exp_timer().count()));
    // the whole history is in the database: nothing older to ask a phone for
    row->set_history_exhausted(true);
}

void SessionClient::fillMessage(const void *message, v2::MessageRow *row) const
{
    const auto &m = *static_cast<const sc::Message *>(message);
    const QString convo = qs(m.conversation.to_string());
    row->set_id(sd(chatKey(convo) + u'/' + QString::number(m.id)));
    row->set_chat_id(sd(chatKey(convo)));
    row->set_chat_name(sd(d->convoName(convo)));
    const QString sender = hex(m.sender);
    auto *p = row->mutable_sender();
    p->set_id(sd(chatKey(sender)));
    p->set_name(sd(m.outgoing ? tr("You") : d->convoName(sender)));
    p->set_self(m.outgoing);
    p->set_avatar_path(sd(pictureOf(m.outgoing ? m_sessionId : sender)));
    row->set_from_me(m.outgoing);
    row->set_t_ms(msOf(m.timestamp));
    if (m.send_state) {
        switch (*m.send_state) {
        case sc::SendState::pending:
        case sc::SendState::sending:
        case sc::SendState::uploading:
            row->set_status(v2::MESSAGE_STATUS_PENDING);
            break;
        case sc::SendState::sent:
            row->set_status(v2::MESSAGE_STATUS_SENT);
            break;
        case sc::SendState::failed:
        case sc::SendState::interrupted:
        case sc::SendState::unsendable:
            row->set_status(v2::MESSAGE_STATUS_FAILED);
            row->set_error(sd(*m.send_state == sc::SendState::unsendable
                                  ? tr("The file to send is gone")
                                  : tr("Not sent")));
            break;
        }
    }
    if (m.deleted) {
        row->set_revoked(true);
        row->mutable_text_body();
        return;
    }
    if (m.reply) {
        auto *q = row->mutable_reply_to();
        if (m.reply->message_id)
            q->set_message_id(sd(chatKey(convo) + u'/' + QString::number(*m.reply->message_id)));
        const QString author = hex(m.reply->author);
        auto *qp = q->mutable_sender();
        qp->set_id(sd(chatKey(author)));
        const bool mine = author == m_sessionId;
        qp->set_self(mine);
        qp->set_name(sd(mine ? tr("You") : d->convoName(author)));
        if (const auto &orig = m.reply->message) {
            QString text = qs(orig->body);
            if (text.isEmpty() && !orig->attachments.empty())
                text = orig->attachments.front().filename ? u"📄 "_s + qs(*orig->attachments.front().filename)
                                                          : tr("📷 Photo");
            q->set_text(sd(text.left(300)));
        } else {
            q->set_text(sd(tr("The original message is not here")));
        }
    }

    const QString body = qs(m.body);
    row->set_text(sd(body));
    if (m.attachments.empty()) {
        row->mutable_text_body();
        return;
    }
    // the first file in the message's own body; the rest are named below it
    const sc::Attachment &a = m.attachments.front();
    const QString mime = a.content_type ? qs(*a.content_type) : QString();
    const QString path = d->filePath(m.id, a);
    v2::Media *media = nullptr;
    if (a.voice_message) {
        media = row->mutable_voice()->mutable_media();
        row->mutable_voice()->set_played(true);
    } else if (mime.startsWith("image/"_L1) && m.gallery_viewable) {
        media = mime == "image/gif"_L1 ? row->mutable_gif()->mutable_media() : row->mutable_image()->mutable_media();
    } else if (mime.startsWith("video/"_L1)) {
        media = row->mutable_video()->mutable_media();
    } else if (mime.startsWith("audio/"_L1)) {
        media = row->mutable_audio()->mutable_media();
    } else {
        auto *doc = row->mutable_document();
        doc->set_filename(sd(a.filename ? qs(*a.filename) : tr("File")));
        media = doc->mutable_media();
    }
    media->set_mime(sd(mime));
    if (a.width)
        media->set_width(*a.width);
    if (a.height)
        media->set_height(*a.height);
    if (a.size)
        media->set_size_bytes(quint64(std::max<int64_t>(0, *a.size)));
    if (QFileInfo::exists(path)) {
        media->set_path(sd(path));
    } else if (d->fetching.contains(QString::number(m.id) + u"/0"_s)) {
        media->set_downloading(true);
    } else if (a.availability == sc::AttachmentAvailability::not_found) {
        media->set_download_error(sd(tr("The file is no longer on the server")));
    } else if (a.availability == sc::AttachmentAvailability::unreadable) {
        media->set_download_error(sd(tr("The file cannot be read")));
    }
    if (m.attachments.size() > 1) {
        QStringList names;
        for (size_t i = 1; i < m.attachments.size(); ++i)
            names << (m.attachments[i].filename ? qs(*m.attachments[i].filename) : tr("File"));
        row->set_text(sd((body.isEmpty() ? QString() : body + u"\n\n"_s)
                         + tr("Also attached (open Session to see them): %1").arg(names.join(u", "_s))));
    }
    row->set_fallback(sd(previewOf(sc::MessagePreview{.body = {}, .filenames = {a.filename.value_or("")},
                                                      .outgoing = m.outgoing, .voice_message = a.voice_message,
                                                      .all_images = m.gallery_viewable})));
}

void SessionClient::notify(const void *message)
{
    const auto &m = *static_cast<const sc::Message *>(message);
    const QString convo = qs(m.conversation.to_string());
    const auto it = d->convos.find(convo);
    if (it != d->convos.end()
        && (it->second.mute_until() > std::chrono::system_clock::now()
            || it->second.notifications() == session::config::notify_mode::disabled))
        return;
    v2::MessageRow row;
    fillMessage(&m, &row);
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
        n->set_count(uint(std::max(1, it != d->convos.end() ? it->second.unread() : 1)));
        n->set_t_ms(row.t_ms());
        n->set_sound(true);
        emitUpdate(sub, u);
    }
}

// A conversation's picture as a file, or "" until there is one: the first
// ask fetches it (libsession decrypts it and keeps its own cache), and the
// rows showing it are sent again once it is here.
QString SessionClient::pictureOf(const QString &convo) const
{
    const auto it = d->convos.find(convo);
    if (it == d->convos.end() && convo == m_sessionId && !convo.isEmpty()) {
        // our own, with no Note to Self to carry it: from our profile, once a run
        const QString path = d->filesDir + u"/picture-self.png"_s;
        if (!d->pictures.contains(path)) {
            d->pictures.insert(path);
            auto *self = const_cast<SessionClient *>(this);
            QTimer::singleShot(0, self, [self, convo, path] { self->fetchPicture(convo, path); });
        }
        return QFileInfo::exists(path) ? path : QString();
    }
    if (it == d->convos.end() || it->second.picture().url.empty())
        return {};
    const QString path = d->picturePath(convo, it->second.picture().url);
    if (QFileInfo::exists(path))
        return path;
    if (!d->pictures.contains(path)) {
        d->pictures.insert(path);
        auto *self = const_cast<SessionClient *>(this);
        QTimer::singleShot(0, self, [self, convo, path] { self->fetchPicture(convo, path); });
    }
    return {};
}

void SessionClient::fetchPicture(const QString &convo, const QString &path)
{
    if (!d->client)
        return;
    d->client->profile_picture(
        sc::ConversationId::parse(sd(convo)),
        [this, convo, path](session::Expected<std::optional<std::vector<std::byte>>> r) {
            if (!r || !*r) {
                if (!r)
                    qCInfo(lcSession) << "no picture for" << convo << errorText(r.error());
                return;
            }
            QImage img;
            img.loadFromData(reinterpret_cast<const uchar *>((*r)->data()), int((*r)->size()));
            if (img.isNull()) {
                qCInfo(lcSession) << "picture for" << convo << "does not decode";
                return;
            }
            // a square, as big as an avatar ever gets
            img = img.scaled(256, 256, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            img = img.copy((img.width() - 256) / 2, (img.height() - 256) / 2, 256, 256);
            if (!img.save(path, "PNG"))
                return;
            // everything that shows it
            for (Sub &s : m_subs) {
                if (s.kind == "chats"_L1 && m_chatsLoaded)
                    fullChats(s);
                else if (s.kind == "chat"_L1 && s.chat == convo)
                    sendChat(s);
                else if (s.kind == "self"_L1 && convo == m_sessionId)
                    sendSelf(s);
                else if (s.kind == "messages"_L1 && (s.chat == convo || convo == m_sessionId))
                    fetchHistory(s.id, int(std::max<uint>(s.limit, 60)), false);
            }
        });
}

// fetches an attachment into the files folder, then shows its message again
void SessionClient::fetchFile(qint64 messageId, int index, Reply reply)
{
    const QString key = QString::number(messageId) + u'/' + QString::number(index);
    if (!d->client || d->fetching.contains(key)) {
        if (reply)
            reply({}, {});
        return;
    }
    d->fetching.insert(key);
    d->client->attachment_data(
        messageId, size_t(index), nullptr,
        [this, messageId, index, key, reply](session::Expected<std::vector<std::byte>> data) {
            d->fetching.remove(key);
            d->client->message(messageId, [this, messageId, index, data = std::move(data), reply](
                                              session::Expected<std::optional<sc::Message>> m) {
                if (!m || !*m || size_t(index) >= (*m)->attachments.size()) {
                    if (reply)
                        reply({}, errorMap(tr("No such message"), u"ERROR_CODE_NOT_FOUND"_s));
                    return;
                }
                const sc::Message &msg = **m;
                if (!data) {
                    qCInfo(lcSession) << "attachment" << messageId << index << "not fetched:" << errorText(data.error());
                    if (reply)
                        reply({}, errorMap(errorText(data.error())));
                } else {
                    QFile f(d->filePath(messageId, msg.attachments[size_t(index)]));
                    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
                        f.write(reinterpret_cast<const char *>(data->data()), qint64(data->size()));
                    if (reply)
                        reply({{u"path"_s, f.fileName()}}, {});
                }
                std::vector<sc::Message> one{msg};
                const QString convo = qs(msg.conversation.to_string());
                for (Sub &s : m_subs) {
                    if (s.kind != "messages"_L1 || s.chat != convo)
                        continue;
                    v2::ViewUpdate u;
                    auto *up = u.add_changes()->mutable_upsert();
                    up->set_id(sd(chatKey(convo) + u'/' + QString::number(msg.id)));
                    up->set_sort(be64(quint64(msOf(msg.timestamp))) + be64(quint64(msg.id)));
                    fillMessage(&msg, up->mutable_message());
                    emitUpdate(s, u);
                }
            });
        });
}

// ---------------------------------------------------------------- views

void SessionClient::fullChats(Sub &sub)
{
    const QString filter = sub.params.value(u"filter"_s).toString();
    v2::ViewUpdate u;
    u.set_reset(true);
    // hidden conversations (the "archive") are not in libsession's lists
    const bool archived = sub.params.value(u"archived"_s).toBool();
    for (const auto &[id, c] : d->convos) {
        if (archived)
            break;
        if ((filter == "CHAT_FILTER_DIRECT"_L1 && !c.dm()) || (filter == "CHAT_FILTER_GROUPS"_L1 && c.dm()))
            continue;
        auto *up = u.add_changes()->mutable_upsert();
        auto *row = up->mutable_chat();
        fillChat(&c, row);
        up->set_id(row->id());
        up->set_sort(be64(~quint64(row->last_ms())));
    }
    u.mutable_ready()->set_exhausted(true);
    emitUpdate(sub, u);
}

void SessionClient::sendChat(Sub &sub)
{
    const auto it = d->convos.find(sub.chat);
    if (it == d->convos.end())
        return;
    v2::ViewUpdate u;
    auto *up = u.add_changes()->mutable_upsert();
    up->set_id(sd(chatKey(sub.chat)));
    fillChat(&it->second, up->mutable_chat());
    u.mutable_ready();
    emitUpdate(sub, u);
}

void SessionClient::fetchHistory(quint64 subId, int limit, bool older)
{
    auto it = m_subs.find(subId);
    if (it == m_subs.end() || !d->client)
        return;
    sc::ConversationId cid = sc::ConversationId::parse(sd(it->chat));
    std::optional<sc::MessageCursor> before;
    if (older && it->oldestId)
        before = sc::MessageCursor{session::sys_ms{std::chrono::milliseconds{it->oldestMs}}, it->oldestId};
    it->loading = true;
    d->client->conversation(cid, [this, subId, limit, older, before](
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
        (*c)->messages(limit, before, [this, subId, limit, older](session::Expected<std::vector<sc::Message>> msgs) {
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
                    up->set_id(sd(chatKey(s.chat) + u'/' + QString::number(m.id)));
                    up->set_sort(be64(quint64(msOf(m.timestamp))) + be64(quint64(m.id)));
                    fillMessage(&m, up->mutable_message());
                    m_notified.insert(m.id);
                    // pictures fetched as they come into view
                    if (!m.attachments.empty() && m.gallery_viewable
                        && !QFileInfo::exists(d->filePath(m.id, m.attachments.front())))
                        fetchFile(m.id, 0, nullptr);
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
        });
    });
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

#else // no libsession

void SessionClient::openClient() {}
void SessionClient::closeClient() {}
void SessionClient::accountReady() {}
void SessionClient::createAccount(const QString &) {}
void SessionClient::restoreAccount(const QString &) {}
QString SessionClient::recoveryPassword() { return {}; }
void SessionClient::setDisplayName(const QString &) {}
void SessionClient::logout() {}
void SessionClient::recountUnread() {}
void SessionClient::fillChat(const void *, v2::ChatRow *) const {}
void SessionClient::fillMessage(const void *, v2::MessageRow *) const {}
void SessionClient::notify(const void *) {}
QString SessionClient::pictureOf(const QString &) const { return {}; }
void SessionClient::fetchPicture(const QString &, const QString &) {}
void SessionClient::fetchFile(qint64, int, Reply reply)
{
    if (reply)
        reply({}, errorMap(u"no Session"_s, u"ERROR_CODE_UNAVAILABLE"_s));
}
void SessionClient::fullChats(Sub &sub)
{
    v2::ViewUpdate u;
    u.set_reset(true);
    u.mutable_ready()->set_exhausted(true);
    emitUpdate(sub, u);
}
void SessionClient::sendChat(Sub &) {}
void SessionClient::fetchHistory(quint64, int, bool) {}
void SessionClient::sendSelf(Sub &sub) { fullChats(sub); }

#endif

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
    sub.chat = convoOf(params.value(u"chat_id"_s).toString());
    m_subs.insert(id, sub);
    view->subscribed(id, {});
    qCDebug(lcSession) << this << "subscribe" << viewName << params;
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

void SessionClient::runMethod(const QString &method, const QVariantMap &params, Reply reply)
{
#ifdef KMESSAGING_SESSION
    auto fail = [reply](const QString &message, const QString &code = u"ERROR_CODE_INTERNAL"_s) {
        if (reply)
            reply({}, errorMap(message, code));
    };
    auto done = [reply](session::Expected<void> r) {
        if (reply)
            reply({}, r ? QVariantMap() : errorMap(errorText(r.error())));
    };
    if (!d->client || !m_ready) {
        fail(tr("Not logged in to Session"), u"ERROR_CODE_UNAVAILABLE"_s);
        return;
    }
    const QString chatId = params.value(u"chat_id"_s).toString();
    const QString messageId = params.value(u"message_id"_s).toString();
    const QString convo = convoOf(!chatId.isEmpty() ? chatId : messageId);
    const auto found = d->convos.find(convo);
    sc::AnyConversation *c = found != d->convos.end() ? &found->second : nullptr;

    try {
        if (method == "send_text"_L1 || method == "send_media"_L1) {
            sc::OutgoingMessage out;
            if (method == "send_text"_L1) {
                out.body = sd(params.value(u"text"_s).toString());
            } else {
                out.body = sd(params.value(u"caption"_s).toString());
                const QString path = params.value(u"path"_s).toString();
                sc::OutgoingAttachment a;
                a.path = std::filesystem::path(sd(path));
                a.content_type = sd(QMimeDatabase().mimeTypeForFile(path).name());
                a.filename = sd(QFileInfo(path).fileName());
                a.voice_message = params.value(u"voice"_s).toBool()
                    || params.value(u"kind"_s).toString() == "voice_note"_L1;
                if (params.value(u"width"_s).toInt() > 0)
                    a.width = uint32_t(params.value(u"width"_s).toInt());
                if (params.value(u"height"_s).toInt() > 0)
                    a.height = uint32_t(params.value(u"height"_s).toInt());
                out.attachments.push_back(std::move(a));
            }
            const qint64 replyTo = messageOf(params.value(u"reply_to"_s).toString());
            if (replyTo >= 0)
                out.reply_to = replyTo;
            d->client->send_message(sc::ConversationId::parse(sd(convo)), std::move(out),
                                    [reply, convo](session::Expected<int64_t> id) {
                if (!reply)
                    return;
                if (id)
                    reply({{u"message_id"_s, chatKey(convo) + u'/' + QString::number(*id)}}, {});
                else
                    reply({}, errorMap(errorText(id.error())));
            });
        } else if (method == "chat_mark_read"_L1) {
            if (!c)
                return fail(tr("No such chat"), u"ERROR_CODE_NOT_FOUND"_s);
            c->mark_read(done);
        } else if (method == "chat_mark_unread"_L1) {
            if (!c)
                return fail(tr("No such chat"), u"ERROR_CODE_NOT_FOUND"_s);
            c->set_marked_unread(params.value(u"unread"_s, true).toBool(), done);
        } else if (method == "chat_pin"_L1) {
            if (!c)
                return fail(tr("No such chat"), u"ERROR_CODE_NOT_FOUND"_s);
            c->set_priority(params.value(u"pinned"_s).toBool() ? 1 : 0, done);
        } else if (method == "chat_archive"_L1) {
            // hidden from the list, as Session hides a conversation
            if (!c)
                return fail(tr("No such chat"), u"ERROR_CODE_NOT_FOUND"_s);
            c->set_priority(params.value(u"archived"_s).toBool() ? -1 : 0, done);
        } else if (method == "chat_mute"_L1) {
            if (!c)
                return fail(tr("No such chat"), u"ERROR_CODE_NOT_FOUND"_s);
            const bool muted = params.value(u"muted"_s).toBool();
            const qint64 ms = params.value(u"duration_ms"_s).toLongLong();
            using namespace std::chrono;
            if (!muted) {
                c->set_mute_until(sys_seconds{}, done);
                c->set_notifications(session::config::notify_mode::defaulted, [](session::Expected<void>) {});
            } else if (ms > 0) {
                c->set_mute_until(time_point_cast<seconds>(system_clock::now() + milliseconds(ms)), done);
            } else {
                c->set_notifications(session::config::notify_mode::disabled, done);
            }
        } else if (method == "message_delete"_L1) {
            const qint64 id = messageOf(messageId);
            if (params.value(u"for_everyone"_s).toBool())
                d->client->delete_message_everywhere(id, [reply](session::Expected<bool> r) {
                    if (reply)
                        reply({}, r ? QVariantMap() : errorMap(errorText(r.error())));
                });
            else
                d->client->delete_message(id, [reply](session::Expected<bool> r) {
                    if (reply)
                        reply({}, r ? QVariantMap() : errorMap(errorText(r.error())));
                });
        } else if (method == "message_revoke"_L1) {
            d->client->delete_message_everywhere(messageOf(messageId), [reply](session::Expected<bool> r) {
                if (reply)
                    reply({}, r ? QVariantMap() : errorMap(errorText(r.error())));
            });
        } else if (method == "send_cancel"_L1) {
            d->client->delete_message(messageOf(messageId), [reply](session::Expected<bool> r) {
                if (reply)
                    reply({}, r ? QVariantMap() : errorMap(errorText(r.error())));
            });
        } else if (method == "send_retry"_L1) {
            d->client->retry_send(messageOf(messageId), nullptr, [reply](session::Expected<bool> r) {
                if (reply)
                    reply({}, r ? QVariantMap() : errorMap(errorText(r.error())));
            });
        } else if (method == "media_download"_L1) {
            fetchFile(messageOf(messageId), params.value(u"index"_s).toInt(), reply);
        } else if (method == "message_forward"_L1) {
            // a copy of its text and files, sent to each chat
            const qint64 id = messageOf(messageId);
            const QStringList to = params.value(u"to_chat_ids"_s).toStringList();
            d->client->message(id, [this, to, reply](session::Expected<std::optional<sc::Message>> m) {
                if (!m || !*m) {
                    if (reply)
                        reply({}, errorMap(tr("No such message"), u"ERROR_CODE_NOT_FOUND"_s));
                    return;
                }
                for (const QString &chat : to) {
                    const QString target = convoOf(chat);
                    sc::OutgoingMessage out;
                    out.body = (*m)->body;
                    for (const sc::Attachment &a : (*m)->attachments) {
                        const QString path = d->filePath((*m)->id, a);
                        if (!QFileInfo::exists(path))
                            continue;
                        sc::OutgoingAttachment oa;
                        oa.path = std::filesystem::path(sd(path));
                        oa.content_type = a.content_type;
                        oa.filename = a.filename;
                        oa.width = a.width;
                        oa.height = a.height;
                        out.attachments.push_back(std::move(oa));
                    }
                    if (out.body.empty() && out.attachments.empty())
                        continue;
                    d->client->send_message(sc::ConversationId::parse(sd(target)), std::move(out),
                                            [](session::Expected<int64_t>) {});
                }
                if (reply)
                    reply({}, {});
            });
        } else if (method == "start_chat"_L1) {
            const QString target = params.value(u"session_id"_s).toString().trimmed().toLower();
            if (!isSessionId(target))
                return fail(tr("A Session ID is 66 characters, starting with 05"), u"ERROR_CODE_INVALID"_s);
            QByteArray raw = QByteArray::fromHex(target.toLatin1());
            const auto *bytes = reinterpret_cast<const std::byte *>(raw.constData());
            d->client->open_dm(sc::ConversationId::dm(std::span<const std::byte, 33>(bytes, 33)),
                               [this, reply](session::Expected<std::optional<sc::DM>> dm) {
                if (!dm || !*dm) {
                    if (reply)
                        reply({}, errorMap(dm ? tr("Could not start the chat") : errorText(dm.error())));
                    return;
                }
                const QString id = qs((*dm)->id.to_string());
                d->convos.insert_or_assign(id, sc::AnyConversation(std::move(**dm)));
                for (Sub &s : m_subs)
                    if (s.kind == "chats"_L1 && m_chatsLoaded)
                        fullChats(s);
                if (reply)
                    reply({{u"chat_id"_s, chatKey(id)}}, {});
                Q_EMIT chatStarted(chatKey(id));
            });
        } else if (method == "search_chats"_L1) {
            const QString q = params.value(u"query"_s).toString().trimmed();
            QVariantList out;
            for (const auto &[id, conv] : d->convos) {
                const QString name = conv.display_name().empty() ? id : qs(conv.display_name());
                if (name.contains(q, Qt::CaseInsensitive) || id.startsWith(q, Qt::CaseInsensitive))
                    out << QVariantMap{{u"chat_id"_s, chatKey(id)}, {u"name"_s, name}};
            }
            if (reply)
                reply({{u"chats"_s, out}}, {});
        } else if (method == "chat_typing"_L1 || method == "session_update"_L1
                   || method == "message_mark_played"_L1 || method == "chat_request_older"_L1) {
            // nothing of the sort in Session's client (yet)
            if (reply)
                reply({}, {});
        } else {
            qCInfo(lcSession) << "no such method:" << method;
            fail(tr("Session can't do this yet"), u"ERROR_CODE_UNKNOWN_METHOD"_s);
        }
    } catch (const std::exception &e) {
        fail(QString::fromUtf8(e.what()));
    }
#else
    Q_UNUSED(method)
    Q_UNUSED(params)
    if (reply)
        reply({}, errorMap(u"Kmessaging was built without Session"_s, u"ERROR_CODE_UNAVAILABLE"_s));
#endif
}
