#include "bridge.h"
#include "openable.h"
#include "linkpreviews.h"

#include "chatfilter.h"

#include "accountdirs.h"
#include "cookies.h"
#include "media.h"
#include "platform.h"
#include "pbconvert.h"
#include "settings.h"
#include "view.h"
#include "whatevr/v2/frame.pb.h"

#include <utility>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QJsonArray>
#include <QUrl>
#include <QJsonDocument>
#include <QLibrary>
#include <QLoggingCategory>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QLocale>
#include <QStandardPaths>
#include <QThreadPool>

#include <algorithm>

Q_LOGGING_CATEGORY(lcBridge, "kmessaging.bridge", QtInfoMsg)

namespace v2 = whatevr::v2;
using namespace Qt::StringLiterals;

namespace {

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

QString str(const QJsonObject &o, QLatin1StringView key)
{
    return o.value(key).toString();
}

QJsonObject obj(const QJsonObject &o, QLatin1StringView key)
{
    return o.value(key).toObject();
}

qint64 num(const QJsonObject &o, QLatin1StringView key)
{
    // (out of what the type holds, the conversion may give anything)
    const double d = o.value(key).toDouble();
    return d > -9e18 && d < 9e18 ? qint64(d) : 0;
}

QVariantMap errorMap(const QString &message, const QString &code = u"ERROR_CODE_INTERNAL"_s)
{
    return {{u"code"_s, code}, {u"message"_s, message}};
}

QVariantMap errorMap(const QJsonObject &e)
{
    return errorMap(str(e, "message"_L1), u"ERROR_CODE_"_s + str(e, "code"_L1).toUpper());
}

BridgedConnection *s_connection = nullptr;
Bridges *s_bridges = nullptr;

} // namespace

// ---------------------------------------------------------------- the library

// what this app needs of the bridge (its api.APIRevision)
constexpr int kBridgeApi = 6;

BridgedConnection::BridgedConnection(QObject *parent)
    : QObject(parent)
{
    s_connection = this;
    m_retry.setInterval(2000);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &BridgedConnection::start);
    // (once the event loop runs: the window first)
    QTimer::singleShot(0, this, &BridgedConnection::start);
}

BridgedConnection::~BridgedConnection()
{
    if (s_connection == this)
        s_connection = nullptr;
    // the answers that never came: their callbacks may hold QML functions,
    // which have to go before the engine does (main() deletes us first)
    m_pending.clear();
    // it saves and closes what it has; nothing comes from it after this
    if (m_handle > 0 && m_stop(m_handle) != KMB_OK)
        qCWarning(lcBridge) << "the bridge did not stop in time";
}

BridgedConnection *BridgedConnection::instance()
{
    return s_connection;
}

bool BridgedConnection::load()
{
    if (m_start)
        return true;
    const QStringList places = Platform::get().bridgeLibraries();
    QString path = places.constFirst();
    for (const QString &p : std::as_const(places)) {
        if (QFile::exists(p)) {
            path = QFileInfo(p).canonicalFilePath();
            break;
        }
    }
    QLibrary lib(path);
    lib.setLoadHints(QLibrary::ResolveAllSymbolsHint | QLibrary::PreventUnloadHint);
    // (its own functions, whatever else the app has under the same names)
    const auto abi = lib.load() ? reinterpret_cast<decltype(&kmb_abi_version)>(lib.resolve("kmb_abi_version")) : nullptr;
    if (abi && abi() == KMB_ABI) {
        m_send = reinterpret_cast<decltype(m_send)>(lib.resolve("kmb_send"));
        m_stop = reinterpret_cast<decltype(m_stop)>(lib.resolve("kmb_stop"));
        m_start = m_send && m_stop ? reinterpret_cast<decltype(m_start)>(lib.resolve("kmb_start")) : nullptr;
    }
    if (!m_start) {
        qCWarning(lcBridge) << "can't use" << path << (abi ? u"(another version)"_s : lib.errorString());
        setError(tr("A file of the app is missing or damaged: %1. Install Kmessaging again.").arg(QDir::toNativeSeparators(path)));
    }
    return m_start;
}

void BridgedConnection::start()
{
    if (m_handle > 0 || !load())
        return;
    if (!std::exchange(m_lookedForOld, true))
        Platform::get().beforeBridge();
    const QByteArray config = QJsonDocument(QJsonObject{
        {"data_dir"_L1, accountdirs::bridged(QStringLiteral(KMESSAGING_BRIDGED))},
        {"version"_L1, u"" KMESSAGING_VERSION ""_s},
        {"crash_file"_L1, Platform::get().crashFile()},
        {"demo"_L1, qEnvironmentVariableIntValue("KMESSAGING_BRIDGED_DEMO") == 1},
    }).toJson(QJsonDocument::Compact);
    m_handle = m_start(reinterpret_cast<const uint8_t *>(config.constData()), int32_t(config.size()), &BridgedConnection::fromBridge, this);
    if (m_handle > 0) {
        // (Go's runtime is up by now, its handlers in place)
        Platform::get().bridgeStarted(reinterpret_cast<const void *>(m_start));
        setError({});
        return;
    }
    qCWarning(lcBridge) << "the bridge did not start:" << m_handle;
    if (m_handle == KMB_IN_USE) {
        // (one that is still closing, usually)
        setError(tr("Its data is in use by another program, perhaps another Kmessaging that is still closing."));
        m_retry.start();
    } else {
        setError(tr("The folder with its data can't be opened."));
    }
}

void BridgedConnection::setError(const QString &why)
{
    if (m_error == why)
        return;
    m_error = why;
    Q_EMIT upChanged();
}

// on a thread of the bridge's: the bytes over to ours
void BridgedConnection::fromBridge(void *context, const uint8_t *data, int32_t size)
{
    auto *self = static_cast<BridgedConnection *>(context);
    QMetaObject::invokeMethod(self, [self, raw = QByteArray(reinterpret_cast<const char *>(data), size)] {
        self->onMessage(raw);
    }, Qt::QueuedConnection);
}

void BridgedConnection::request(const QString &method, const QJsonObject &params, Callback cb)
{
    if (!m_up) {
        if (cb)
            cb({}, QJsonObject{{"code"_L1, u"unavailable"_s}, {"message"_L1, tr("The bridge is not running")}});
        return;
    }
    const qint64 id = m_nextId++;
    const bool hasCallback = bool(cb);
    if (hasCallback)
        m_pending.insert(id, std::move(cb));
    QJsonObject req{{"id"_L1, id}, {"method"_L1, method}, {"params"_L1, params}};
    const QByteArray raw = QJsonDocument(req).toJson(QJsonDocument::Compact);
    m_send(m_handle, reinterpret_cast<const uint8_t *>(raw.constData()), int32_t(raw.size()));
    // an answer that doesn't come is given up on (after 30 s); login_wait waits
    // on purpose (a QR code or an approval on the phone can take minutes) and
    // ends when the bridge answers or the login is cancelled; older messages
    // come with their pictures, and the bridge ends that itself
    if (hasCallback && method != "login_wait"_L1 && method != "older"_L1) {
        QTimer::singleShot(m_patience, this, [this, id] {
            const Callback timedOut = m_pending.take(id);
            if (timedOut)
                timedOut({}, QJsonObject{{"code"_L1, u"timeout"_s}, {"message"_L1, tr("The bridge did not answer in time")}});
        });
    }
}

void BridgedConnection::onMessage(const QByteArray &raw)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(raw, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        qCWarning(lcBridge) << "invalid JSON from the bridge:" << parseError.errorString();
        return;
    }
    const QJsonObject m = document.object();
    if (const QString kind = str(m, "update"_L1); kind == "ready"_L1) {
        if (m.value("api"_L1).toInt() < kBridgeApi) {
            qCWarning(lcBridge) << "the bridge speaks revision" << m.value("api"_L1).toInt() << "of" << kBridgeApi;
            setError(tr("The app and its bridge are of different versions. Install Kmessaging again."));
            return;
        }
        m_up = true;
        Q_EMIT upChanged();
        request(u"hello"_s, {}, [this](const QJsonObject &r, const QJsonObject &) { Q_EMIT hello(r); });
        return;
    } else if (!kind.isEmpty()) {
        Q_EMIT update(m);
        return;
    }
    if (const Callback cb = m_pending.take(num(m, "id"_L1)))
        cb(obj(m, "result"_L1), obj(m, "error"_L1));
}

// ---------------------------------------------------------------- a network

BridgeClient::BridgeClient(const QString &network, const QString &display, const QString &prefix, QObject *parent)
    : Service(parent)
    , m_network(network)
    , m_display(display)
    , m_prefix(prefix)
{
    auto *conn = BridgedConnection::instance();
    connect(conn, &BridgedConnection::upChanged, this, &BridgeClient::onUpConnectionChanged);
    connect(conn, &BridgedConnection::hello, this, &BridgeClient::onHello);
    connect(conn, &BridgedConnection::update, this, &BridgeClient::onUpdate);
    m_peopleTimer.setSingleShot(true);
    m_peopleTimer.setInterval(450);
    connect(&m_peopleTimer, &QTimer::timeout, this, &BridgeClient::searchPeopleRemote);
    m_reloadTimer.setSingleShot(true);
    m_reloadTimer.setInterval(1500);
    connect(&m_reloadTimer, &QTimer::timeout, this, [this] {
        if (std::exchange(m_helloAgain, false))
            BridgedConnection::instance()->request(u"hello"_s, {}, [this](const QJsonObject &r, const QJsonObject &) {
                onHello(r);
            });
        else
            loadChats();
    });
    m_typingTimer.setInterval(1000);
    connect(&m_typingTimer, &QTimer::timeout, this, [this] {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const QStringList rooms = m_typing.keys();
        for (const QString &room : rooms) {
            auto &who = m_typing[room];
            bool changed = false;
            for (auto it = who.begin(); it != who.end();) {
                if (it.value() < now) {
                    it = who.erase(it);
                    changed = true;
                } else {
                    ++it;
                }
            }
            if (changed)
                sendTyping(room);
        }
        if (m_typing.isEmpty())
            m_typingTimer.stop();
    });
}

bool BridgeClient::daemonUp() const
{
    return BridgedConnection::instance() && BridgedConnection::instance()->isUp();
}

QString BridgeClient::bridgeError() const
{
    return BridgedConnection::instance() ? BridgedConnection::instance()->error() : QString();
}

QString BridgeClient::memoryCounts() const
{
    qsizetype window = 0;
    for (const Sub &s : m_subs)
        window += s.events.size();
    return u"%1 chats, %2 presences, %3 seen, %4 in %5 views"_s.arg(m_rooms.size())
        .arg(m_presence.size())
        .arg(m_seen.size())
        .arg(window)
        .arg(m_subs.size());
}

bool BridgeClient::isConnected() const
{
    return daemonUp() && !m_logins.isEmpty();
}

bool BridgeClient::loggedOut() const
{
    return daemonUp() && std::any_of(m_logins.cbegin(), m_logins.cend(), [](const QVariant &l) {
        const QString state = l.toMap().value(u"state"_s).toString();
        return state == "BAD_CREDENTIALS"_L1 || state == "LOGGED_OUT"_L1;
    });
}

QString BridgeClient::roomOf(const QString &id) const
{
    if (!id.startsWith(m_prefix + u':'))
        return {};
    const QString rest = id.mid(m_prefix.size() + 1);
    return rest.section(u'/', 0, 0);
}

QString BridgeClient::eventOf(const QString &id) const
{
    const qsizetype bar = id.indexOf(u'/');
    return bar < 0 ? QString() : id.mid(bar + 1);
}

void BridgeClient::onUpConnectionChanged()
{
    if (!daemonUp()) {
        m_chatsLoaded = false;
        m_olderAsked.clear();
        // its login processes went with it
        closeWebLogin();
        m_process.clear();
        m_firstLogin = false;
        setBusy(false);
        setStep({});
        Q_EMIT stateChanged();
        Q_EMIT serviceConnectedChanged();
    } else {
        Q_EMIT stateChanged();
    }
}

void BridgeClient::onHello(const QJsonObject &info)
{
    const bool was = isConnected();
    const QVariantList before = m_logins;
    for (const QJsonValue &v : info.value("networks"_L1).toArray()) {
        const QJsonObject n = v.toObject();
        if (str(n, "name"_L1) != m_network)
            continue;
        m_flows = localized(n.value("flows"_L1).toArray().toVariantList()).toList();
        m_logins = n.value("logins"_L1).toArray().toVariantList();
        if (n.value("failed_newer"_L1).toBool())
            setError(tr("The data of %1 was last used by a newer version of Kmessaging, and this one can't read it. Nothing is lost: update the app. The other networks work.").arg(m_display));
        else if (const QString why = str(n, "failed"_L1); !why.isEmpty())
            setError(tr("%1 did not start: %2").arg(m_display, why));
    }
    // none of the accounts there were is left: their chats go with them
    const auto stays = [this](const QVariant &old) {
        return std::any_of(m_logins.cbegin(), m_logins.cend(), [&old](const QVariant &now) {
            return now.toMap().value(u"id"_s) == old.toMap().value(u"id"_s);
        });
    };
    const bool others = !before.isEmpty() && std::none_of(before.cbegin(), before.cend(), stays);
    if (others)
        forgetAccounts();
    Q_EMIT stateChanged();
    for (Sub &sub : m_subs)
        if (sub.kind == "self"_L1)
            sendSelf(sub);
    // only a real change: views resubscribe on it, which resets the list
    if (isConnected() != was || others)
        Q_EMIT serviceConnectedChanged();
    if (isConnected())
        m_chatsLoaded ? scheduleReload() : loadChats();
}

void BridgeClient::forgetAccounts()
{
    ++m_accountsNo;
    m_loading = m_reloadAgain = false;
    m_reloadTimer.stop();
    m_chatsLoaded = false;
    m_rooms.clear();
    m_presence.clear();
    m_typing.clear();
    m_seen.clear();
    m_notified.clear();
    m_olderAsked.clear();
    m_noOlder.clear();
    recountUnread();
    // (the views ask anew; until they are answered they show nothing)
    for (Sub &sub : m_subs) {
        sub.events.clear();
        sub.oldest.clear();
        v2::ViewUpdate u;
        u.set_reset(true);
        emitUpdate(sub, u);
    }
}

void BridgeClient::scheduleReload()
{
    if (!m_reloadTimer.isActive())
        m_reloadTimer.start();
}

void BridgeClient::loadChats()
{
    if (m_loading) {
        m_reloadAgain = true;
        return;
    }
    m_loading = true;
    BridgedConnection::instance()->request(u"chats"_s, {{"network"_L1, m_network}},
                                           [this, accounts = m_accountsNo](const QJsonObject &r, const QJsonObject &err) {
        if (accounts != m_accountsNo)
            return;
        m_loading = false;
        if (!err.isEmpty() && !m_chatsLoaded) {
            // no list yet: an empty one would stay until the next start
            QTimer::singleShot(3000, this, [this] {
                if (!m_chatsLoaded && isConnected())
                    loadChats();
            });
        }
        if (err.isEmpty()) {
            QHash<QString, QJsonObject> rooms;
            for (const QJsonValue &v : r.value("chats"_L1).toArray()) {
                const QJsonObject room = v.toObject();
                rooms.insert(str(room, "id"_L1), room);
            }
            if (!m_chatsLoaded) {
                // the first list: the views get it whole
                m_rooms = rooms;
                m_chatsLoaded = true;
                recountUnread();
                for (Sub &s : m_subs) {
                    if (s.kind == "chats"_L1)
                        fullChats(s);
                    else if (s.kind == "chat"_L1)
                        sendChat(s); // (asked for before there was a list: linked chats)
                }
            } else {
                // a reload: only the rows that changed, so the list keeps its place
                QStringList gone;
                for (auto it = m_rooms.cbegin(); it != m_rooms.cend(); ++it)
                    if (!rooms.contains(it.key()))
                        gone << it.key();
                QStringList changed;
                for (auto it = rooms.cbegin(); it != rooms.cend(); ++it)
                    if (m_rooms.value(it.key()) != it.value())
                        changed << it.key();
                m_rooms = rooms;
                recountUnread();
                for (const QString &room : std::as_const(changed))
                    roomChanged(room);
                for (const QString &room : std::as_const(gone))
                    roomGone(room);
            }
        }
        if (m_reloadAgain) {
            m_reloadAgain = false;
            scheduleReload();
        }
    });
}

void BridgeClient::recountUnread()
{
    int n = 0;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const QJsonObject &r : std::as_const(m_rooms)) {
        if (num(r, "muted_until"_L1) > now)
            continue;
        const int u = r.value("unread"_L1).toInt();
        n += u > 0 ? u : (r.value("marked_unread"_L1).toBool() ? 1 : 0);
    }
    if (n != m_unread) {
        m_unread = n;
        Q_EMIT unreadChanged();
    }
}

void BridgeClient::onUpdate(const QJsonObject &u)
{
    if (str(u, "network"_L1) != m_network)
        return;
    const QString kind = str(u, "update"_L1);
    if (kind == "room"_L1) {
        const QJsonObject room = obj(u, "room"_L1);
        m_rooms.insert(str(room, "id"_L1), room);
        recountUnread();
        roomChanged(str(room, "id"_L1));
    } else if (kind == "room_deleted"_L1) {
        const QString room = str(u, "room"_L1);
        m_rooms.remove(room);
        recountUnread();
        roomGone(room);
    } else if (kind == "event"_L1) {
        eventChanged(obj(u, "event"_L1), true);
    } else if (kind == "event_removed"_L1) {
        // deleted for me: out of the windows that hold it
        const QString room = str(u, "room"_L1);
        const QString id = str(u, "event"_L1);
        for (Sub &s : m_subs) {
            if (s.kind != "messages"_L1 || s.room != room)
                continue;
            if (s.asking > 0) {
                s.changed.remove(id);
                s.gone.insert(id);
            }
            if (!s.events.remove(id))
                continue;
            if (s.oldest == id) {
                // (older ones are asked for by it)
                s.oldest.clear();
                std::string least;
                for (auto it = s.events.cbegin(); it != s.events.cend(); ++it)
                    if (const std::string key = sortKey(*it); least.empty() || key < least) {
                        least = key;
                        s.oldest = it.key();
                    }
            }
            v2::ViewUpdate vu;
            vu.add_changes()->mutable_remove()->set_id(sd(messageKey(room, id)));
            emitUpdate(s, vu);
        }
    } else if (kind == "presence"_L1) {
        const QString room = str(u, "room"_L1);
        m_presence.insert(room, u);
        for (Sub &s : m_subs)
            if (s.kind == "presence"_L1 && s.room == room)
                sendPresence(s);
    } else if (kind == "history"_L1) {
        // older messages arrived (backfill): the windows of that room again
        const QString room = str(u, "room"_L1);
        const qint64 until = num(u, "until"_L1);
        for (auto it = m_subs.begin(); it != m_subs.end(); ++it) {
            if (it->kind != "messages"_L1 || it->room != room)
                continue;
            const qint64 oldest = it->events.contains(it->oldest) ? num(it->events.value(it->oldest), "ts"_L1) : 0;
            if (until > 0 && oldest > 0 && until <= oldest) {
                // all of it before what the window shows, which stays as it
                // is (someone is reading there): there is more to scroll to
                it->exhausted = false;
                v2::ViewUpdate more;
                more.mutable_ready()->set_exhausted(false);
                emitUpdate(*it, more);
            } else {
                fetchHistory(it->id, int(std::max<qsizetype>(it->limit, it->events.size())));
            }
        }
        olderEnded(room);
    } else if (kind == "typing"_L1) {
        const QString room = str(u, "room"_L1);
        const QString user = str(u, "user"_L1);
        if (u.value("typing"_L1).toBool()) {
            const qint64 timeout = std::max<qint64>(num(u, "timeout_ms"_L1), 1000);
            m_typing[room].insert(user, QDateTime::currentMSecsSinceEpoch() + timeout);
            m_typingTimer.start();
        } else {
            m_typing[room].remove(user);
        }
        sendTyping(room);
    } else if (kind == "receipt"_L1) {
        // the read ticks of our messages in that room
        const QString room = str(u, "room"_L1);
        for (Sub &s : m_subs) {
            if (s.kind != "messages"_L1 || s.room != room)
                continue;
            QStringList ids;
            for (auto it = s.events.cbegin(); it != s.events.cend(); ++it)
                if (it->value("from_me"_L1).toBool() && !it->value("read"_L1).toBool())
                    ids << it.key();
            for (const QString &id : std::as_const(ids))
                askAgain(id);
        }
    } else if (kind == "state"_L1 || kind == "logins"_L1) {
        // (another account's chats, perhaps; what the bridge knows it says
        // again when asked)
        if (kind == "logins"_L1)
            m_noOlder.clear();
        BridgedConnection::instance()->request(u"hello"_s, {}, [this](const QJsonObject &r, const QJsonObject &) {
            onHello(r);
        });
    } else if (kind == "profile"_L1) {
        // names and pictures in the list (DMs show their person), and the
        // account's own (onHello reloads the list too)
        if (m_chatsLoaded) {
            m_helloAgain = true;
            scheduleReload();
        }
    }
}

// ---------------------------------------------------------------- login

// ---------------------------------------------------------------- connector texts

namespace
{
struct L10nText {
    const char *key;
    const char *text; // English template, {param} placeholders
    const char *one; // English singular of a plural, or null
    const char *plural; // the count parameter of a plural, or null
};

const L10nText kL10nTexts[] = {
#include "bridge_l10n.inc"
};

const L10nText *l10nText(const QString &key)
{
    static const QHash<QString, const L10nText *> byKey = [] {
        QHash<QString, const L10nText *> h;
        for (const L10nText &t : kL10nTexts)
            h.insert(QString::fromLatin1(t.key), &t);
        return h;
    }();
    return byKey.value(key);
}

bool isL10nMessage(const QVariantMap &m)
{
    if (m.value(u"text"_s).typeId() != QMetaType::QString)
        return false;
    for (auto it = m.cbegin(); it != m.cend(); ++it)
        if (it.key() != "text"_L1 && it.key() != "key"_L1 && it.key() != "params"_L1)
            return false;
    return true;
}

// a connector's l10n.Message ({key, text, params}) in the app's language
QString l10nString(const QVariantMap &m)
{
    const L10nText *t = l10nText(m.value(u"key"_s).toString());
    if (!t)
        return m.value(u"text"_s).toString(); // unknown or not localizable: the English text
    const QVariantMap params = m.value(u"params"_s).toMap();
    QString out;
    if (t->plural) {
        const int n = params.value(QString::fromLatin1(t->plural)).toInt();
        out = QCoreApplication::translate("BridgeText", t->text, nullptr, n);
        if (out == QString::fromUtf8(t->text) && n == 1)
            out = QString::fromUtf8(t->one);
    } else {
        out = QCoreApplication::translate("BridgeText", t->text);
    }
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        const QVariant &v = it.value();
        const QString value = v.typeId() == QMetaType::QVariantMap ? l10nString(v.toMap()) : v.toString();
        out.replace(u'{' + it.key() + u'}', value);
    }
    return out;
}
}

// every l10n.Message in a step or a flow list turned into translated text
QVariant BridgeClient::localized(const QVariant &v)
{
    if (v.typeId() == QMetaType::QVariantMap) {
        QVariantMap m = v.toMap();
        if (isL10nMessage(m))
            return l10nString(m);
        for (auto it = m.begin(); it != m.end(); ++it)
            it.value() = localized(it.value());
        return m;
    }
    if (v.typeId() == QMetaType::QVariantList) {
        QVariantList l = v.toList();
        for (QVariant &x : l)
            x = localized(x);
        return l;
    }
    return v;
}

void BridgeClient::setStep(const QVariantMap &stepIn)
{
    const QVariantMap step = localized(stepIn).toMap();
    // select options are {value, label} now and were bare strings before:
    // always objects for the page
    m_step = step;
    QVariantMap input = m_step.value(u"user_input"_s).toMap();
    QVariantList fields = input.value(u"fields"_s).toList();
    for (QVariant &f : fields) {
        QVariantMap field = f.toMap();
        QVariantList options = field.value(u"options"_s).toList();
        for (QVariant &o : options) {
            if (o.typeId() == QMetaType::QString)
                o = QVariantMap{{u"value"_s, o}, {u"label"_s, o}};
        }
        field.insert(u"options"_s, options);
        f = field;
    }
    if (!fields.isEmpty()) {
        input.insert(u"fields"_s, fields);
        m_step.insert(u"user_input"_s, input);
    }
    Q_EMIT stepChanged();
}

void BridgeClient::setBusy(bool b)
{
    if (m_busy != b) {
        m_busy = b;
        Q_EMIT busyChanged();
    }
}

void BridgeClient::setError(const QString &e)
{
    m_lastError = e;
    Q_EMIT lastErrorChanged();
}

void BridgeClient::stepReply(const QJsonObject &result, const QJsonObject &error)
{
    setBusy(false);
    if (!error.isEmpty()) {
        setError(str(error, "message"_L1));
        return;
    }
    setError({});
    m_process = str(result, "process"_L1);
    const QJsonObject step = obj(result, "step"_L1);
    if (str(step, "type"_L1) == "complete"_L1) {
        m_process.clear();
        setStep({});
        setFirstLogin(false);
        BridgedConnection::instance()->request(u"hello"_s, {}, [this](const QJsonObject &r, const QJsonObject &) {
            onHello(r);
        });
        return;
    }
    // a passkey works only on the network's own page or app
    if (const QString type = str(step, "type"_L1); type != "display_and_wait"_L1 && type != "user_input"_L1 && type != "cookies"_L1) {
        qCWarning(lcBridge) << m_network << "login step not known here:" << type;
        cancelLogin();
        setError(type == "webauthn"_L1 ? tr("%1 asks for a passkey, which Kmessaging can't use. Try the other way to log in.").arg(m_display)
                                       : tr("%1 asks for something Kmessaging doesn't know yet. Try the other way to log in.").arg(m_display));
        return;
    }
    setStep(step.toVariantMap());
    if (str(step, "type"_L1) == "display_and_wait"_L1) {
        // the code or link shows; the daemon answers when it was used
        const QString process = m_process;
        BridgedConnection::instance()->request(u"login_wait"_s, {{"process"_L1, process}},
                                               [this, process](const QJsonObject &r, const QJsonObject &e) {
            if (process != m_process)
                return;
            if (e.isEmpty()) {
                stepReply(r, e);
                return;
            }
            // the code on show is of no use any more: back to the ways to log
            // in, with why
            const QString why = str(e, "message"_L1);
            cancelLogin();
            setError(why);
        });
    }
}

void BridgeClient::startLogin(const QString &flow)
{
    if (!m_process.isEmpty())
        cancelLogin();
    setFirstLogin(!isConnected());
    setBusy(true);
    setError({});
    BridgedConnection::instance()->request(u"login_start"_s, {{"network"_L1, m_network}, {"flow"_L1, flow}},
                                           [this](const QJsonObject &r, const QJsonObject &e) { stepReply(r, e); });
}

// a phone number typed without the country code: in Poland nine digits are a
// Polish number (+48), as the phone's contacts are
static QString withCountryCode(const QString &query)
{
    QString digits = query;
    digits.remove(QRegularExpression(u"[\\s().-]"_s));
    static const QRegularExpression nine(u"^\\d{9}$"_s);
    if (nine.match(digits).hasMatch() && QLocale::system().territory() == QLocale::Poland)
        return u"+48"_s + digits;
    return query;
}

// A number to log in with, its country code in front; empty: it has none.
// WhatsApp gives a code for any number there may be, and one without the
// country code is someone else's: the phone then refuses the code.
static QString loginNumber(const QString &typed)
{
    QString n = withCountryCode(typed.trimmed());
    n.remove(QRegularExpression(u"[^\\d+]"_s));
    if (n.startsWith("00"_L1))
        n = u'+' + n.mid(2);
    // (long enough to have it, only the plus was left out)
    static const QRegularExpression whole(u"^[1-9]\\d{10,14}$"_s), good(u"^\\+[1-9]\\d{6,14}$"_s);
    if (whole.match(n).hasMatch())
        n.prepend(u'+');
    return good.match(n).hasMatch() ? n : QString();
}

void BridgeClient::submitLogin(const QVariantMap &input)
{
    if (m_process.isEmpty())
        return;
    QVariantMap answers = input;
    if (m_network == "whatsapp"_L1 && answers.contains(u"phone_number"_s)) {
        const QString number = loginNumber(answers.value(u"phone_number"_s).toString());
        if (number.isEmpty()) {
            setError(tr("Type the whole number with the country code, for example +48 600 100 200."));
            return;
        }
        answers[u"phone_number"_s] = number;
    }
    setBusy(true);
    // the daemon takes strings only: an option object gives its value
    QJsonObject in;
    for (auto it = answers.cbegin(); it != answers.cend(); ++it) {
        const QVariant &v = it.value();
        in.insert(it.key(), v.typeId() == QMetaType::QVariantMap ? v.toMap().value(u"value"_s).toString() : v.toString());
    }
    BridgedConnection::instance()->request(u"login_submit"_s,
                                           {{"process"_L1, m_process}, {"input"_L1, in}},
                                           [this](const QJsonObject &r, const QJsonObject &e) { stepReply(r, e); });
}

QVariantMap BridgeClient::parseCookies(const QString &pasted)
{
    return cookiesFrom(pasted);
}

void BridgeClient::submitCookies(const QString &pasted)
{
    const QVariantMap cookies = parseCookies(pasted);
    if (cookies.isEmpty()) {
        setError(tr("No cookies found in what was pasted"));
        return;
    }
    submitLogin(cookies);
}

// ---- the cookies step in a window of the app's own (src/weblogin/request.h)

bool BridgeClient::webLoginAvailable() const
{
    const QVariantMap params = m_step.value(u"cookies"_s).toMap();
    if (m_step.value(u"type"_s).toString() != "cookies"_L1
        || !params.value(u"url"_s).toString().startsWith("https://"_L1)
        || params.value(u"js_required"_s).toBool() || params.value(u"hidden"_s).toBool())
        return false;
    // plain cookies only: a step may ask for what a script of its own finds
    // (a script that only helps the page along is run: request.h)
    bool any = false;
    const QVariantList fields = params.value(u"fields"_s).toList();
    for (const QVariant &f : fields) {
        const QVariantMap field = f.toMap();
        const QVariantMap source = field.value(u"sources"_s).toList().value(0).toMap();
        if (source.value(u"type"_s).toString() == "cookie"_L1)
            any = true;
        else if (field.value(u"required"_s).toBool())
            return false;
    }
    return any && Platform::get().hasWebLogin();
}

void BridgeClient::openWebLogin()
{
    if (m_webLogin || m_busy || !webLoginAvailable())
        return;
    setError({});
    const QVariantMap params = m_step.value(u"cookies"_s).toMap();
    QByteArray request;
    const auto line = [&request](const QStringList &fields) {
        QStringList clean = fields;
        for (QString &f : clean)
            f.remove(QRegularExpression(u"[\t\r\n]"_s));
        request += clean.join(u'\t').toUtf8() + '\n';
    };
    line({u"url"_s, params.value(u"url"_s).toString()});
    line({u"title"_s, tr("Log in to %1").arg(m_display)});
    line({u"agent"_s, params.value(u"user_agent"_s).toString()});
    line({u"pattern"_s, params.value(u"wait_for_url_pattern"_s).toString()});
    const QVariantList fields = params.value(u"fields"_s).toList();
    for (const QVariant &f : fields) {
        const QVariantMap field = f.toMap();
        const QVariantMap source = field.value(u"sources"_s).toList().value(0).toMap();
        if (source.value(u"type"_s).toString() == "cookie"_L1)
            line({u"cookie"_s, source.value(u"name"_s).toString(), source.value(u"cookie_domain"_s).toString(),
                  field.value(u"required"_s).toBool() ? u"1"_s : u"0"_s});
    }
    // a session the bridge already began (a check Instagram asks for)
    const QVariantList initial = params.value(u"initial_cookies"_s).toList();
    for (const QVariant &c : initial) {
        const QVariantMap cookie = c.toMap();
        line({u"set"_s, cookie.value(u"name"_s).toString(), cookie.value(u"value"_s).toString(),
              cookie.value(u"domain"_s).toString(), cookie.value(u"path"_s).toString()});
    }
    for (const auto &[when, key] : {std::pair{u"start"_s, u"init_js"_s}, {u"ready"_s, u"extract_js"_s}})
        if (const QString js = params.value(key).toString(); !js.isEmpty())
            line({u"script"_s, when, QString::fromLatin1(js.toUtf8().toHex())});
    line({u"end"_s});

    m_webLogin = Platform::get().openWebLogin(request, this);
    if (!m_webLogin)
        return;
    connect(m_webLogin, &WebLogin::finished, this, &BridgeClient::webLoginEnded);
    Q_EMIT webLoginOpenChanged();
}

void BridgeClient::webLoginEnded(const QByteArray &answer, const QString &trouble)
{
    if (sender() != m_webLogin)
        return; // closed from here
    m_webLogin->deleteLater();
    m_webLogin.clear();
    Q_EMIT webLoginOpenChanged();
    // cookie name -> the field it answers (the same with every step so far)
    QHash<QString, QString> ids;
    const QVariantList fields = m_step.value(u"cookies"_s).toMap().value(u"fields"_s).toList();
    for (const QVariant &f : fields) {
        const QVariantMap field = f.toMap();
        ids.insert(field.value(u"sources"_s).toList().value(0).toMap().value(u"name"_s).toString(),
                   field.value(u"id"_s).toString());
    }
    QVariantMap cookies;
    const QList<QByteArray> lines = answer.split('\n');
    for (const QByteArray &raw : lines) {
        const QStringList f = QString::fromUtf8(raw).split(u'\t');
        if (f.value(0) == "cookie"_L1 && ids.contains(f.value(1))) {
            cookies.insert(ids.value(f.value(1)), f.value(2));
        } else if (f.value(0) == "done"_L1) {
            submitLogin(cookies);
            return;
        } else if (f.value(0) == "cancel"_L1) {
            return;
        } else if (f.value(0) == "error"_L1) {
            qCWarning(lcBridge) << "weblogin:" << f.value(1) << f.value(2);
            setError(f.value(1) == "no-webview"_L1
                         ? tr("Windows has no up-to-date WebView2 Runtime, which draws the login page. Install it from "
                              "Microsoft (developer.microsoft.com/microsoft-edge/webview2), or copy the cookies by hand.")
                         : tr("The login window did not work (%1). The cookies can be copied by hand.").arg(f.value(2)));
            return;
        }
    }
    setError(tr("The login window did not work (%1). The cookies can be copied by hand.").arg(trouble));
}

void BridgeClient::closeWebLogin()
{
    if (!m_webLogin)
        return;
    delete std::exchange(m_webLogin, nullptr);
    Q_EMIT webLoginOpenChanged();
}

void BridgeClient::cancelLogin()
{
    closeWebLogin();
    if (!m_process.isEmpty())
        BridgedConnection::instance()->request(u"login_cancel"_s, {{"process"_L1, m_process}});
    m_process.clear();
    setBusy(false);
    setStep({});
    setFirstLogin(false);
}

void BridgeClient::setFirstLogin(bool on)
{
    if (m_firstLogin != on) {
        m_firstLogin = on;
        Q_EMIT stateChanged();
    }
}

void BridgeClient::logout(const QString &loginId)
{
    BridgedConnection::instance()->request(u"logout"_s, {{"network"_L1, m_network}, {"login"_L1, loginId}},
                                           [this](const QJsonObject &, const QJsonObject &e) {
        if (!e.isEmpty())
            setError(str(e, "message"_L1));
    });
}

// ---------------------------------------------------------------- rows

QString BridgeClient::previewText(const QString &preview) const
{
    // kinds shown by a fixed label; named: the file's name follows (m.file)
    struct Label { const char *text; bool named; };
    static const QHash<QString, Label> labels = {
        {u"m.image"_s,    {QT_TRANSLATE_NOOP("BridgeClient", "📷 Photo"), false}},
        {u"m.video"_s,    {QT_TRANSLATE_NOOP("BridgeClient", "🎥 Video"), false}},
        {u"m.audio"_s,    {QT_TRANSLATE_NOOP("BridgeClient", "🎤 Voice message"), false}},
        {u"m.file"_s,     {"📄", true}},
        {u"m.location"_s, {QT_TRANSLATE_NOOP("BridgeClient", "📍 Location"), false}},
        {u"sticker"_s,    {QT_TRANSLATE_NOOP("BridgeClient", "Sticker"), false}},
    };

    if (preview == u"🚫"_s)
        return tr("This message was deleted");
    if (preview == u"call:video"_s)
        return tr("📹 Incoming video call");
    if (preview.startsWith(u"call:"_s))
        return tr("📞 Incoming call");
    if (preview == u"unsupported:xma"_s)
        return tr("Unsupported message (a call, perhaps)");
    if (preview == u"unsupported:gone"_s)
        return tr("Attachment not available");
    if (preview.startsWith(u"unsupported:"_s))
        return tr("Unsupported message");
    const qsizetype colon = preview.indexOf(u':');
    if (colon <= 0)
        return preview;
    const auto it = labels.constFind(preview.left(colon));
    if (it == labels.cend())
        return preview;
    if (it->named)
        return QString::fromUtf8(it->text) + u' ' + preview.mid(colon + 1);
    return QCoreApplication::translate("BridgeClient", it->text);
}

// the daemon's word for a message of mine that is not out, or `out`
static v2::MessageStatus statusOf(const QString &status, v2::MessageStatus out)
{
    return status == "sending"_L1 ? v2::MESSAGE_STATUS_PENDING : status == "failed"_L1 ? v2::MESSAGE_STATUS_FAILED : out;
}

void BridgeClient::fillChat(const QJsonObject &room, v2::ChatRow *row) const
{
    const QString id = str(room, "id"_L1);
    row->set_id(sd(chatKey(id)));
    row->set_name(sd(str(room, "name"_L1)));
    const bool dm = room.value("is_dm"_L1).toBool();
    row->set_type(dm ? v2::CHAT_TYPE_DIRECT : v2::CHAT_TYPE_GROUP);
    row->set_avatar_path(sd(str(room, "avatar_path"_L1)));
    // the last message; with the marks of deleted ones hidden, the last that is
    // still there (as if the deleted had never come: its time too)
    const QJsonObject kept = room.value("kept"_L1).toObject();
    const bool hide = !kept.isEmpty() && Settings::instance() && Settings::instance()->hideDeleted();
    const QJsonObject &last = hide ? kept : room;
    const QString preview = str(last, "preview"_L1);
    if (!preview.isEmpty()) {
        auto *p = row->mutable_preview();
        QString text = previewText(preview);
        const QString from = str(last, "preview_from"_L1);
        if (!from.isEmpty() && !dm)
            text = from.section(u' ', 0, 0) + u": "_s + text;
        p->set_text(sd(text.left(200)));
        p->set_from_me(last.value("preview_mine"_L1).toBool());
        if (p->from_me())
            p->set_status(statusOf(str(last, "preview_status"_L1), v2::MESSAGE_STATUS_SENT));
    }
    row->set_last_ms(hide && num(kept, "ts"_L1) > 0 ? num(kept, "ts"_L1) : num(room, "last_ts"_L1));
    row->set_unread(uint(std::max(0, room.value("unread"_L1).toInt())));
    row->set_marked_unread(room.value("marked_unread"_L1).toBool());
    row->set_history_exhausted(m_noOlder.contains(id));
    row->set_loading_older(m_olderAsked.contains(id));
    const qint64 muted = num(room, "muted_until"_L1);
    row->set_muted(muted > QDateTime::currentMSecsSinceEpoch());
    if (row->muted())
        row->set_mute_end_ms(muted);
    const QStringList tags = str(room, "tags"_L1).split(u',', Qt::SkipEmptyParts);
    row->set_pinned(tags.contains("m.favourite"_L1));
    row->set_archived(tags.contains("m.lowpriority"_L1));
    row->set_blocked(room.value("blocked"_L1).toBool());
    row->set_blockable(dm);
}

std::string BridgeClient::sortKey(const QJsonObject &ev) const
{
    // time first, then the order they were stored in: the photos of one
    // Messenger message all have the same time
    const quint64 ts = quint64(num(ev, "ts"_L1));
    return be64(ts) + be64(quint64(num(ev, "seq"_L1))) + sd(str(ev, "id"_L1));
}

static void fillMediaRow(const QJsonObject &ev, v2::Media *media)
{
    const QJsonObject c = obj(ev, "content"_L1);
    const QJsonObject info = obj(c, "info"_L1);
    media->set_mime(sd(str(info, "mimetype"_L1)));
    media->set_width(uint(std::max(0, info.value("w"_L1).toInt())));
    media->set_height(uint(std::max(0, info.value("h"_L1).toInt())));
    media->set_size_bytes(quint64(std::max<qint64>(0, num(info, "size"_L1))));
    media->set_duration_ms(num(info, "duration"_L1));
    media->set_path(sd(str(ev, "media_path"_L1)));
    media->set_thumbnail_path(sd(str(ev, "thumb_path"_L1)));
}

// Matrix's HTML, as StyledText takes it: no reply fallback, and of the tags
// only those of formatting, without attributes. Qt would load an <img> by
// itself, and so tell its server who reads the message and when
static QString cleanHtml(QString html)
{
    static const QRegularExpression reply(u"<mx-reply>[\\s\\S]*?</mx-reply>"_s);
    html.remove(reply);
    static const QSet<QString> kept{u"b"_s, u"strong"_s, u"i"_s, u"em"_s, u"u"_s, u"s"_s, u"del"_s, u"strike"_s, u"code"_s, u"pre"_s,
                                    u"tt"_s, u"br"_s, u"p"_s, u"blockquote"_s, u"ul"_s, u"ol"_s, u"li"_s, u"h1"_s, u"h2"_s,
                                    u"h3"_s, u"h4"_s, u"h5"_s, u"h6"_s, u"sub"_s, u"sup"_s, u"hr"_s};
    static const QRegularExpression tag(u"^<(/?)([A-Za-z][A-Za-z0-9]*)(?![A-Za-z0-9-])"_s);
    static const QRegularExpression href(u"\\bhref\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)')"_s, QRegularExpression::CaseInsensitiveOption);
    QString out;
    out.reserve(html.size());
    qsizetype at = 0;
    while (at < html.size()) {
        const qsizetype open = html.indexOf(u'<', at);
        out += QStringView(html).mid(at, open < 0 ? -1 : open - at);
        if (open < 0)
            break;
        const QChar next = open + 1 < html.size() ? html.at(open + 1) : QChar();
        const qsizetype close = next.isLetter() || next == u'/' || next == u'!' ? html.indexOf(u'>', open) : -1;
        if (close < 0) { // (no tag: a "<" somebody wrote)
            out += "&lt;"_L1;
            at = open + 1;
            continue;
        }
        const QString whole = html.mid(open, close - open + 1);
        at = close + 1;
        const auto m = tag.match(whole);
        const QString name = m.captured(2).toLower();
        if (kept.contains(name)) {
            out += u'<' + m.captured(1) + name + u'>';
        } else if (name == "a"_L1) {
            if (!m.captured(1).isEmpty()) {
                out += "</a>"_L1;
                continue;
            }
            const auto h = href.match(whole);
            const QString to = h.captured(1).isEmpty() ? h.captured(2) : h.captured(1);
            QString plain = to;
            if (openable(QUrl(plain.replace("&amp;"_L1, "&"_L1))))
                out += "<a href=\""_L1 + QString(to).replace(u'"', "&quot;"_L1) + "\">"_L1;
        }
    }
    return out;
}

void BridgeClient::fillMessage(const QJsonObject &ev, v2::MessageRow *row) const
{
    const QString room = str(ev, "room"_L1);
    const QString id = str(ev, "id"_L1);
    row->set_id(sd(messageKey(room, id)));
    row->set_chat_id(sd(chatKey(room)));
    row->set_chat_name(sd(str(m_rooms.value(room), "name"_L1)));
    const bool mine = ev.value("from_me"_L1).toBool();
    auto *sender = row->mutable_sender();
    sender->set_id(sd(m_prefix + u':' + str(ev, "sender"_L1)));
    sender->set_name(sd(mine ? tr("You") : str(ev, "sender_name"_L1)));
    sender->set_avatar_path(sd(str(ev, "sender_avatar_path"_L1)));
    sender->set_self(mine);
    row->set_from_me(mine);
    row->set_starred(ev.value("starred"_L1).toBool());
    const qint64 ts = num(ev, "ts"_L1);
    row->set_t_ms(ts);
    if (mine) {
        // READ/SENT come from the receipts, not from the daemon's status
        row->set_status(statusOf(str(ev, "status"_L1),
                                 ev.value("read"_L1).toBool() ? v2::MESSAGE_STATUS_READ : v2::MESSAGE_STATUS_SENT));
        row->set_error(sd(str(ev, "error"_L1)));
        // Messenger takes edits for 15 minutes
        if (row->status() != v2::MESSAGE_STATUS_PENDING)
            row->set_edit_until_ms(ts + 15 * 60 * 1000);
    }
    if (ev.value("redacted"_L1).toBool()) {
        row->set_revoked(true);
        row->mutable_text_body();
        return;
    }
    for (const QJsonValue &v : ev.value("reactions"_L1).toArray()) {
        const QJsonObject r = v.toObject();
        auto *rc = row->add_reaction_counts();
        rc->set_emoji(sd(str(r, "key"_L1)));
        rc->set_count(uint(r.value("count"_L1).toInt()));
        rc->set_mine(r.value("me"_L1).toBool());
    }
    const QJsonObject reply = obj(ev, "reply_to"_L1);
    if (!reply.isEmpty()) {
        auto *q = row->mutable_reply_to();
        q->set_message_id(sd(messageKey(room, str(reply, "id"_L1))));
        auto *qs = q->mutable_sender();
        qs->set_id(sd(m_prefix + u':' + str(reply, "sender"_L1)));
        qs->set_name(sd(reply.value("from_me"_L1).toBool() ? tr("You") : str(reply, "sender_name"_L1)));
        qs->set_self(reply.value("from_me"_L1).toBool());
        q->set_text(sd(previewText(str(reply, "preview"_L1)).left(300)));
        q->set_thumbnail_path(sd(str(reply, "thumb_path"_L1)));
        q->set_video_path(sd(str(reply, "video_path"_L1)));
        q->set_video(reply.value("video"_L1).toBool());
        q->set_link(sd(LinkPreviews::firstUrl(str(reply, "text"_L1))));
        q->set_link_title(sd(str(reply, "link_title"_L1)));
    }

    // the parts of one network message (a Messenger or Instagram message
    // with several photos): the daemon notes the message they came from
    row->set_album_key(sd(str(obj(ev, "content"_L1), "km.album"_L1)));
    row->set_album_order(obj(ev, "content"_L1).value("km.album_part"_L1).toInteger());

    // the newest text of an edited message
    QJsonObject c = obj(ev, "content"_L1);
    const QJsonObject edited = obj(ev, "edited"_L1);
    if (!edited.isEmpty()) {
        row->set_edited(true);
        c = edited;
    }
    const QString type = str(ev, "type"_L1);
    const QString msgtype = str(c, "msgtype"_L1);
    const QString body = str(c, "body"_L1);
    // a file's body is its name, unless a caption came with it
    const bool captioned = !str(c, "filename"_L1).isEmpty() && str(c, "filename"_L1) != body;
    const QString caption = captioned ? body : QString();
    // what the network's connector couldn't show (mautrix-meta's English
    // notice): said in our words, with where to see it
    const QString unsupported = str(ev, "unsupported"_L1);
    if (!unsupported.isEmpty()) {
        row->mutable_unsupported();
        if (unsupported == "gone"_L1) {
            // mautrix-signal's: "Attachment no longer available <name>", and
            // under it the text that came with the file
            const QString rest = body.mid(qstrlen("Attachment no longer available")).trimmed();
            const QString name = rest.section(u"\n\n"_s, 0, 0).trimmed(), text = rest.section(u"\n\n"_s, 1);
            QString said = name.isEmpty()
                ? tr("An attachment is missing: the phone no longer had the file when it handed over the history.")
                : tr("The attachment “%1” is missing: the phone no longer had the file when it handed over the history.").arg(name);
            if (!text.isEmpty())
                said += u"\n\n"_s + text;
            row->set_fallback(sd(said));
            return;
        }
        row->set_fallback(sd(unsupported == "xma"_L1
            ? tr("This message isn't supported here. It is most likely a voice or video call, which Kmessaging can't show yet. Open the %1 app on your phone to see it.").arg(m_display)
            : tr("This message isn't supported here. Open the %1 app on your phone to see it.").arg(m_display)));
        return;
    }
    row->set_fallback(sd(previewText(type == "m.sticker"_L1 ? u"sticker:"_s : msgtype + u':' + body)));
    if (type == "m.sticker"_L1) {
        auto *st = row->mutable_sticker();
        fillMediaRow(ev, st->mutable_media());
        if (st->media().mime().empty())
            st->mutable_media()->set_mime("image/webp");
        // whether it moves, by the file's own header
        QFile f(str(ev, "media_path"_L1));
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray head = f.read(21);
            st->set_animated(head.startsWith("GIF8") || head.startsWith("\x1A\x45\xDF\xA3")
                             || (head.size() == 21 && head.mid(8, 8) == "WEBPVP8X" && (uchar(head[20]) & 0x02)));
        }
        return;
    }
    if (msgtype == "m.image"_L1) {
        row->set_text(sd(caption));
        if (str(obj(c, "info"_L1), "mimetype"_L1) == "image/gif"_L1)
            fillMediaRow(ev, row->mutable_gif()->mutable_media());
        else
            fillMediaRow(ev, row->mutable_image()->mutable_media());
    } else if (msgtype == "m.video"_L1) {
        row->set_text(sd(caption));
        fillMediaRow(ev, row->mutable_video()->mutable_media());
    } else if (msgtype == "m.audio"_L1) {
        row->set_text(sd(caption));
        // (without the ffmpeg program, so on Windows, mautrix-signal leaves a
        // voice message as it came and unmarked; a sound with no name of its
        // own, which it calls "audio.<ext>", is one)
        if (c.contains("org.matrix.msc3245.voice"_L1) || (m_network == "signal"_L1 && body.startsWith("audio."_L1))) {
            auto *voice = row->mutable_voice();
            fillMediaRow(ev, voice->mutable_media());
            // Matrix's waveform is 0..1024; the bars here take 0..100
            const QJsonArray w = obj(c, "org.matrix.msc1767.audio"_L1).value("waveform"_L1).toArray();
            std::string bytes;
            for (const QJsonValue &v : w)
                bytes.push_back(char(std::clamp(v.toInt() * 100 / 1024, 0, 100)));
            voice->set_waveform(bytes);
            voice->set_played(true);
            if (voice->media().duration_ms() == 0)
                voice->mutable_media()->set_duration_ms(num(obj(c, "org.matrix.msc1767.audio"_L1), "duration"_L1));
        } else {
            fillMediaRow(ev, row->mutable_audio()->mutable_media());
        }
    } else if (msgtype == "m.file"_L1) {
        row->set_text(sd(caption));
        auto *doc = row->mutable_document();
        fillMediaRow(ev, doc->mutable_media());
        doc->set_filename(sd(str(c, "filename"_L1).isEmpty() ? body : str(c, "filename"_L1)));
    } else if (msgtype == "m.location"_L1) {
        row->set_text(sd(body));
        row->mutable_text_body();
    } else {
        // a call (mautrix-whatsapp says so in English): in our words, and
        // where to answer it
        const QJsonObject action = obj(c, "com.beeper.action_message"_L1);
        if (str(action, "type"_L1) == "call"_L1) {
            const bool video = str(action, "call_type"_L1) == "video"_L1;
            row->set_text(sd((video ? tr("📹 Incoming video call") : tr("📞 Incoming call")) + u"\n"_s
                             + tr("Answer it in the %1 app on your phone.").arg(m_display)));
            row->mutable_text_body();
            return;
        }
        // a WhatsApp poll (mautrix-whatsapp's text with an English note):
        // the question and its options, voting on the phone
        const QJsonObject poll = obj(c, "org.matrix.msc3381.poll.start"_L1);
        if (!poll.isEmpty()) {
            QString text = u"📊 "_s + str(obj(poll, "question"_L1), "org.matrix.msc1767.text"_L1);
            for (const QJsonValue &a : poll.value("answers"_L1).toArray())
                text += u"\n• "_s + str(a.toObject(), "org.matrix.msc1767.text"_L1);
            text += u"\n\n"_s + tr("A poll: vote in the %1 app on your phone.").arg(m_display);
            row->set_text(sd(text));
            row->mutable_text_body();
            return;
        }
        // m.text, m.notice, m.emote
        QString text = body;
        if (msgtype == "m.emote"_L1)
            text = u"* "_s + str(ev, "sender_name"_L1) + u' ' + body;
        row->set_text(sd(text));
        if (str(c, "format"_L1) == "org.matrix.custom.html"_L1)
            row->set_text_html(sd(cleanHtml(str(c, "formatted_body"_L1))));
        auto *tb = row->mutable_text_body();
        // the card the network sent for a link
        const QJsonObject lp = obj(ev, "link_preview"_L1);
        if (!str(lp, "title"_L1).isEmpty()) {
            auto *p = tb->mutable_link_preview();
            const QString url = str(lp, "url"_L1);
            p->set_url(sd(url));
            p->set_host(sd(str(lp, "site_name"_L1).isEmpty() ? QUrl(url).host() : str(lp, "site_name"_L1)));
            p->set_title(sd(str(lp, "title"_L1)));
            p->set_description(sd(str(lp, "description"_L1)));
            p->set_thumbnail_path(sd(str(lp, "image_path"_L1)));
            p->set_thumbnail_width(uint32_t(num(lp, "width"_L1)));
            p->set_thumbnail_height(uint32_t(num(lp, "height"_L1)));
        }
        return;
    }
    // a caption with formatting (links come as Markdown in body): its HTML
    if (captioned && str(c, "format"_L1) == "org.matrix.custom.html"_L1)
        row->set_text_html(sd(cleanHtml(str(c, "formatted_body"_L1))));
}

// ---------------------------------------------------------------- views

void BridgeClient::emitUpdate(Sub &sub, v2::ViewUpdate &u)
{
    if (!sub.view)
        return;
    u.set_sub(sub.id);
    sub.view->applyUpdate(u);
}

quint64 BridgeClient::subscribe(View *view, const QString &viewName, const QVariantMap &params, uint limit)
{
    // (QML makes the settings, after the networks)
    if (auto *settings = Settings::instance())
        connect(settings, &Settings::hideDeletedChanged, this, &BridgeClient::hideDeletedChanged, Qt::UniqueConnection);
    const quint64 id = m_nextSub++;
    Sub sub;
    sub.id = id;
    sub.view = view;
    sub.kind = viewName;
    sub.params = params;
    sub.limit = limit ? limit : 60;
    sub.room = roomOf(params.value(u"chat_id"_s).toString());
    m_subs.insert(id, sub);
    view->subscribed(id, {});
    QTimer::singleShot(0, this, [this, id] {
        auto it = m_subs.find(id);
        if (it == m_subs.end())
            return;
        Sub &s = *it;
        if (s.kind == "chats"_L1) {
            if (m_chatsLoaded)
                fullChats(s);
        } else if (s.kind == "chat"_L1) {
            // (which chats there are is not known at once: then with the list)
            if (m_chatsLoaded)
                sendChat(s);
        } else if (s.kind == "messages"_L1) {
            fetchHistory(id, int(s.limit));
        } else if (s.kind == "self"_L1) {
            sendSelf(s);
        } else if (s.kind == "presence"_L1 && !s.room.isEmpty()) {
            // what we know now, then WhatsApp's news (only while the app is
            // shown as online: session_update)
            sendPresence(s);
            BridgedConnection::instance()->request(u"presence"_s, {{"network"_L1, m_network}, {"room"_L1, s.room}});
        } else {
            // typing, notifications, presence: nothing to start with
            v2::ViewUpdate u;
            u.set_reset(true);
            u.mutable_ready();
            emitUpdate(s, u);
            if (s.kind == "typing"_L1)
                for (auto t = m_typing.cbegin(); t != m_typing.cend(); ++t)
                    sendTyping(t.key());
        }
    });
    return id;
}

void BridgeClient::unsubscribe(quint64 sub)
{
    m_subs.remove(sub);
}

void BridgeClient::extend(quint64 sub, uint count, bool older)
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
    const quint64 subId = sub;
    const QString before = it->oldest;
    ++it->asking;
    BridgedConnection::instance()->request(u"history"_s,
                                           {{"network"_L1, m_network}, {"room"_L1, it->room},
                                            {"before"_L1, before}, {"limit"_L1, int(count)}},
                                           [this, subId](const QJsonObject &r, const QJsonObject &err) {
        auto it = m_subs.find(subId);
        if (it == m_subs.end())
            return;
        v2::ViewUpdate u;
        // (a page that did not come is not the end: it can be asked for again)
        if (err.isEmpty()) {
            takePage(*it, r, &u);
            it->exhausted = !r.value("more"_L1).toBool();
        }
        pageEnded(*it);
        u.mutable_ready()->set_exhausted(it->exhausted);
        emitUpdate(*it, u);
    });
}

void BridgeClient::takePage(Sub &sub, const QJsonObject &page, v2::ViewUpdate *u)
{
    const QJsonArray events = page.value("events"_L1).toArray();
    std::string least = sub.events.contains(sub.oldest) ? sortKey(sub.events.value(sub.oldest)) : std::string();
    for (const QJsonValue &v : events) {
        QJsonObject ev = v.toObject();
        const QString id = str(ev, "id"_L1);
        if (sub.gone.contains(id))
            continue;
        if (const auto now = sub.changed.constFind(id); now != sub.changed.cend())
            ev = *now;
        sub.events.insert(id, ev);
        const std::string key = sortKey(ev);
        if (least.empty() || key < least) {
            least = key;
            sub.oldest = id;
        }
        m_seen.insert(id);
        auto *up = u->add_changes()->mutable_upsert();
        up->set_id(sd(messageKey(sub.room, id)));
        up->set_sort(key);
        fillMessage(ev, up->mutable_message());
    }
}

void BridgeClient::pageEnded(Sub &sub)
{
    if (--sub.asking > 0)
        return;
    sub.changed.clear();
    sub.gone.clear();
}

void BridgeClient::requestOlder(const QString &room, const Reply &reply)
{
    const auto done = [reply](bool requested) {
        if (reply)
            reply({{u"requested"_s, requested}}, {});
    };
    if (m_olderAsked.contains(room) || m_noOlder.contains(room) || !m_rooms.contains(room)) {
        done(false);
        return;
    }
    const int nth = ++m_olderTry;
    m_olderAsked.insert(room, nth);
    roomChanged(room);
    BridgedConnection::instance()->request(u"older"_s, {{"network"_L1, m_network}, {"room"_L1, room}},
                                           [this, room, nth, reply, done](const QJsonObject &r, const QJsonObject &err) {
        if (!err.isEmpty()) {
            olderEnded(room);
            if (reply)
                reply({}, errorMap(err));
            return;
        }
        if (r.value("pending"_L1).toBool()) {
            // the phone was asked, and answers when it can (a "history"
            // update); not waited for on show for long
            QTimer::singleShot(20000, this, [this, room, nth] {
                if (m_olderAsked.value(room) == nth)
                    olderEnded(room);
            });
        } else {
            if (!r.value("more"_L1).toBool())
                m_noOlder.insert(room);
            m_olderAsked.remove(room);
            roomChanged(room);
        }
        done(true);
    });
}

void BridgeClient::olderEnded(const QString &room)
{
    if (m_olderAsked.remove(room))
        roomChanged(room);
}

void BridgeClient::fullChats(Sub &sub)
{
    const QString filter = sub.params.value(u"filter"_s).toString();
    v2::ViewUpdate u;
    u.set_reset(true);
    for (auto it = m_rooms.cbegin(); it != m_rooms.cend(); ++it) {
        auto *up = u.add_changes()->mutable_upsert();
        auto *row = up->mutable_chat();
        fillChat(*it, row);
        if (!chatPasses(filter, *row)) {
            u.mutable_changes()->RemoveLast();
            continue;
        }
        up->set_id(row->id());
        up->set_sort(be64(~quint64(row->last_ms())));
    }
    u.mutable_ready()->set_exhausted(true);
    emitUpdate(sub, u);
}

bool BridgeClient::can(const QString &feature) const
{
    // what WhatsApp has beyond a Matrix client (kmessaging-bridged's own
    // methods through the connector's whatsmeow)
    static const QStringList whatsapp{u"star"_s, u"delete_for_me"_s, u"played"_s, u"presence"_s};
    return m_network == "whatsapp"_L1 && whatsapp.contains(feature);
}

void BridgeClient::sendSelf(Sub &sub)
{
    v2::ViewUpdate u;
    u.set_reset(true);
    if (!m_logins.isEmpty()) {
        const QVariantMap login = m_logins.first().toMap();
        const QString id = m_prefix + u':' + login.value(u"id"_s).toString();
        auto *up = u.add_changes()->mutable_upsert();
        up->set_id(sd(id));
        auto *row = up->mutable_self();
        row->set_id(sd(id));
        const QString name = login.value(u"profile_name"_s).toString();
        row->set_push_name(sd(name.isEmpty() ? login.value(u"name"_s).toString() : name));
        row->set_avatar_path(sd(login.value(u"avatar_path"_s).toString()));
    }
    u.mutable_ready();
    emitUpdate(sub, u);
}

void BridgeClient::sendPresence(Sub &sub)
{
    v2::ViewUpdate u;
    u.set_reset(true);
    const auto it = m_presence.constFind(sub.room);
    if (it != m_presence.cend()) {
        const QJsonObject &p = *it;
        auto *up = u.add_changes()->mutable_upsert();
        up->set_id(sd(chatKey(sub.room)));
        auto *row = up->mutable_presence();
        row->mutable_person()->set_id(sd(chatKey(sub.room)));
        row->set_availability(p.value("online"_L1).toBool() ? v2::AVAILABILITY_ONLINE : v2::AVAILABILITY_OFFLINE);
        row->set_last_seen_ms(num(p, "last_seen"_L1));
    }
    u.mutable_ready();
    emitUpdate(sub, u);
}

void BridgeClient::hideDeletedChanged()
{
    QStringList rooms;
    for (auto it = m_rooms.cbegin(); it != m_rooms.cend(); ++it)
        if (it->contains("kept"_L1))
            rooms << it.key();
    for (const QString &room : std::as_const(rooms))
        roomChanged(room);
}

// one chat's row, for who watches that chat alone
void BridgeClient::sendChat(Sub &sub)
{
    const auto it = m_rooms.constFind(sub.room);
    if (it == m_rooms.cend()) {
        // (it may yet come: a login brings its chats one by one)
        if (sub.view)
            sub.view->subscribeFailed(u"ERROR_CODE_NOT_FOUND"_s, tr("No such chat"));
        return;
    }
    v2::ViewUpdate u;
    auto *up = u.add_changes()->mutable_upsert();
    up->set_id(sd(chatKey(sub.room)));
    fillChat(*it, up->mutable_chat());
    u.mutable_ready();
    emitUpdate(sub, u);
}

void BridgeClient::roomGone(const QString &room)
{
    for (Sub &sub : m_subs) {
        if (sub.kind != "chats"_L1 && !(sub.kind == "chat"_L1 && sub.room == room))
            continue;
        v2::ViewUpdate u;
        u.add_changes()->mutable_remove()->set_id(sd(chatKey(room)));
        emitUpdate(sub, u);
    }
}

void BridgeClient::roomChanged(const QString &room)
{
    const auto it = m_rooms.constFind(room);
    if (it == m_rooms.cend())
        return;
    for (Sub &sub : m_subs) {
        if (sub.kind == "chat"_L1 && sub.room == room) {
            sendChat(sub);
        } else if (sub.kind == "chats"_L1 && m_chatsLoaded) {
            const QString filter = sub.params.value(u"filter"_s).toString();
            v2::ViewUpdate u;
            auto *up = u.add_changes()->mutable_upsert();
            auto *row = up->mutable_chat();
            fillChat(*it, row);
            up->set_id(row->id());
            if (!chatPasses(filter, *row)) {
                // (one just unblocked leaves the list of the blocked)
                const std::string gone(row->id());
                u.clear_changes();
                u.add_changes()->mutable_remove()->set_id(gone);
                emitUpdate(sub, u);
                continue;
            }
            up->set_sort(be64(~quint64(row->last_ms())));
            emitUpdate(sub, u);
        }
    }
}

void BridgeClient::fetchHistory(quint64 subId, int limit)
{
    auto it = m_subs.find(subId);
    if (it == m_subs.end())
        return;
    ++it->asking;
    BridgedConnection::instance()->request(u"history"_s,
                                           {{"network"_L1, m_network}, {"room"_L1, it->room}, {"limit"_L1, limit}},
                                           [this, subId](const QJsonObject &r, const QJsonObject &err) {
        auto it = m_subs.find(subId);
        if (it == m_subs.end())
            return;
        Sub &s = *it;
        if (!err.isEmpty()) {
            pageEnded(s);
            if (s.view)
                s.view->subscribeFailed(u"ERROR_CODE_UNAVAILABLE"_s, str(err, "message"_L1));
            return;
        }
        v2::ViewUpdate u;
        u.set_reset(true);
        s.events.clear();
        s.oldest.clear();
        takePage(s, r, &u);
        s.exhausted = !r.value("more"_L1).toBool();
        // what came after the page was read
        const QHash<QString, QJsonObject> since = s.changed;
        for (auto ev = since.cbegin(); ev != since.cend(); ++ev) {
            if (s.events.contains(ev.key()) || beyondWindow(s, *ev))
                continue;
            s.events.insert(ev.key(), *ev);
            if (s.oldest.isEmpty() || sortKey(*ev) < sortKey(s.events.value(s.oldest)))
                s.oldest = ev.key();
            auto *up = u.add_changes()->mutable_upsert();
            up->set_id(sd(messageKey(s.room, ev.key())));
            up->set_sort(sortKey(*ev));
            fillMessage(*ev, up->mutable_message());
        }
        pageEnded(s);
        u.mutable_ready()->set_exhausted(s.exhausted);
        emitUpdate(s, u);
    });
}

// older than all the window holds, with more in between that it does not:
// shown, it would stand above a gap. It comes with its page
bool BridgeClient::beyondWindow(const Sub &sub, const QJsonObject &ev) const
{
    return !sub.exhausted && !sub.events.contains(str(ev, "id"_L1)) && sub.events.contains(sub.oldest)
        && sortKey(ev) < sortKey(sub.events.value(sub.oldest));
}

// a message as the bridge has it now
void BridgeClient::askAgain(const QString &event)
{
    BridgedConnection::instance()->request(u"event"_s, {{"network"_L1, m_network}, {"event"_L1, event}},
                                           [this](const QJsonObject &r, const QJsonObject &err) {
        if (err.isEmpty())
            eventChanged(obj(r, "event"_L1), false);
    });
}

void BridgeClient::eventChanged(const QJsonObject &ev, bool live)
{
    const QString room = str(ev, "room"_L1);
    const QString id = str(ev, "id"_L1);
    const bool isNew = !m_seen.contains(id);
    m_seen.insert(id);
    for (Sub &s : m_subs) {
        if (s.kind != "messages"_L1 || s.room != room)
            continue;
        if (s.asking > 0) {
            s.changed.insert(id, ev);
            s.gone.remove(id);
        }
        // what answers it shows it too: not for long what has been deleted,
        // and the new words of an edit
        const QJsonObject was = s.events.value(id);
        if (!was.isEmpty() ? was.value("redacted"_L1) != ev.value("redacted"_L1) || was.value("edited"_L1) != ev.value("edited"_L1)
                                 || was.value("media_path"_L1) != ev.value("media_path"_L1)
                           : !isNew || ev.value("redacted"_L1).toBool()) {
            for (auto it = s.events.cbegin(); it != s.events.cend(); ++it)
                if (it.key() != id && str(obj(*it, "reply_to"_L1), "id"_L1) == id)
                    askAgain(it.key());
        }
        if (beyondWindow(s, ev))
            continue;
        s.events.insert(id, ev);
        if (s.exhausted && s.events.contains(s.oldest) && sortKey(ev) < sortKey(s.events.value(s.oldest)))
            s.oldest = id;
        v2::ViewUpdate u;
        auto *up = u.add_changes()->mutable_upsert();
        up->set_id(sd(messageKey(room, id)));
        up->set_sort(sortKey(ev));
        fillMessage(ev, up->mutable_message());
        emitUpdate(s, u);
    }
    if (live && isNew && !ev.value("from_me"_L1).toBool()
        && num(ev, "ts"_L1) > QDateTime::currentMSecsSinceEpoch() - 5 * 60 * 1000)
        notify(ev);
}

void BridgeClient::sendTyping(const QString &room)
{
    const auto who = m_typing.value(room);
    for (Sub &sub : m_subs) {
        if (sub.kind != "typing"_L1)
            continue;
        v2::ViewUpdate u;
        if (who.isEmpty()) {
            u.add_changes()->mutable_remove()->set_id(sd(chatKey(room)));
        } else {
            auto *up = u.add_changes()->mutable_upsert();
            up->set_id(sd(chatKey(room)));
            auto *row = up->mutable_typing();
            row->set_chat_id(sd(chatKey(room)));
            for (auto it = who.cbegin(); it != who.cend(); ++it) {
                auto *t = row->add_typists();
                t->mutable_person()->set_id(sd(m_prefix + u':' + it.key()));
                // the room's members know the names; the DM's is the room's
                const QJsonObject r = m_rooms.value(room);
                t->mutable_person()->set_name(sd(r.value("is_dm"_L1).toBool() ? str(r, "name"_L1) : QString()));
            }
        }
        emitUpdate(sub, u);
    }
    if (who.isEmpty())
        m_typing.remove(room);
}

void BridgeClient::notify(const QJsonObject &ev)
{
    const QString room = str(ev, "room"_L1);
    const QJsonObject r = m_rooms.value(room);
    if (num(r, "muted_until"_L1) > QDateTime::currentMSecsSinceEpoch())
        return;
    m_notified.insert(room);
    for (Sub &sub : m_subs) {
        if (sub.kind != "notifications"_L1)
            continue;
        v2::ViewUpdate u;
        auto *up = u.add_changes()->mutable_upsert();
        up->set_id(sd(chatKey(room)));
        auto *n = up->mutable_notification();
        n->set_id(sd(chatKey(room)));
        n->set_chat_id(sd(chatKey(room)));
        n->set_message_id(sd(messageKey(room, str(ev, "id"_L1))));
        n->set_title(sd(str(r, "name"_L1)));
        v2::MessageRow row;
        fillMessage(ev, &row);
        n->set_body(row.text().empty() ? std::string(row.fallback()) : std::string(row.text()));
        *n->mutable_sender() = row.sender();
        n->set_avatar_path(sd(str(r, "avatar_path"_L1)));
        n->set_count(uint(std::max(1, r.value("unread"_L1).toInt())));
        n->set_t_ms(num(ev, "ts"_L1));
        n->set_sound(true);
        emitUpdate(sub, u);
    }
}

// ---------------------------------------------------------------- methods

double BridgeClient::call(const QString &method, const QVariantMap &params, const QJSValue &callback)
{
    QPointer<BridgeClient> self(this);
    QJSValue cb = callback;
    runMethod(method, params, [self, cb](const QVariantMap &result, const QVariantMap &error) mutable {
        if (!self)
            return;
        QJSEngine *e = self->m_engine ? self->m_engine : qjsEngine(self);
        if (!error.isEmpty())
            qCWarning(lcBridge) << "method failed:" << error.value(u"message"_s).toString();
        if (!cb.isCallable() || !e)
            return;
        cb.call({error.isEmpty() ? e->toScriptValue(result) : QJSValue(QJSValue::NullValue),
                 error.isEmpty() ? QJSValue(QJSValue::NullValue) : e->toScriptValue(error)});
    });
    return 0;
}

void BridgeClient::call(const QString &method, const QVariantMap &params, Reply reply)
{
    runMethod(method, params, std::move(reply));
}

void BridgeClient::runMethod(const QString &method, const QVariantMap &params, Reply reply)
{
    auto *conn = BridgedConnection::instance();
    const QString chatId = params.value(u"chat_id"_s).toString();
    const QString messageId = params.value(u"message_id"_s).toString();
    const QString room = !chatId.isEmpty() ? roomOf(chatId) : roomOf(messageId);
    const QString event = eventOf(messageId);
    auto done = [reply](const QJsonObject &, const QJsonObject &err) {
        if (reply)
            reply({}, err.isEmpty() ? QVariantMap() : errorMap(err));
    };
    QJsonObject p{{"network"_L1, m_network}, {"room"_L1, room}};

    if (method == "send_text"_L1) {
        p.insert("text"_L1, params.value(u"text"_s).toString());
        p.insert("reply_to"_L1, eventOf(params.value(u"reply_to"_s).toString()));
        conn->request(u"send"_s, p, [this, reply, room](const QJsonObject &r, const QJsonObject &err) {
            if (reply)
                reply(err.isEmpty() ? QVariantMap{{u"message_id"_s, messageKey(room, str(r, "event"_L1))}} : QVariantMap(),
                      err.isEmpty() ? QVariantMap() : errorMap(err));
        });
    } else if (method == "send_media"_L1) {
        const QString path = params.value(u"path"_s).toString();
        QString mime = QMimeDatabase().mimeTypeForFile(path).name();
        QString kind = u"file"_s;
        if (params.value(u"voice"_s).toBool() || params.value(u"kind"_s).toString() == "voice_note"_L1)
            kind = u"voice"_s;
        else if (params.value(u"as_document"_s).toBool())
            kind = u"file"_s;
        else if (params.value(u"kind"_s).toString() == "sticker"_L1)
            kind = u"sticker"_s;
        else if (mime.startsWith("image/"_L1))
            kind = u"image"_s;
        else if (mime.startsWith("video/"_L1))
            kind = u"video"_s;
        else if (mime.startsWith("audio/"_L1))
            kind = u"audio"_s;
        // a voice message is Opus in Ogg (VoiceRecorder), which each system's
        // list of types calls something else (Android's: audio/vorbis), and
        // WhatsApp sends none but this
        if (kind == "voice"_L1 && (path.endsWith(".ogg"_L1) || path.endsWith(".opus"_L1)))
            mime = u"audio/ogg"_s;
        p.insert("path"_L1, path);
        p.insert("mime"_L1, mime);
        p.insert("kind"_L1, kind);
        p.insert("caption"_L1, params.value(u"caption"_s).toString());
        p.insert("width"_L1, params.value(u"width"_s).toInt());
        p.insert("height"_L1, params.value(u"height"_s).toInt());
        p.insert("duration_ms"_L1, params.value(u"duration"_s).toInt() * 1000);
        p.insert("reply_to"_L1, eventOf(params.value(u"reply_to"_s).toString()));
        const auto send = [this, reply, room](const QJsonObject &with) {
            BridgedConnection::instance()->request(u"send_media"_s, with, [this, reply, room](const QJsonObject &r, const QJsonObject &err) {
                if (reply)
                    reply(err.isEmpty() ? QVariantMap{{u"message_id"_s, messageKey(room, str(r, "event"_L1))}} : QVariantMap(),
                          err.isEmpty() ? QVariantMap() : errorMap(err));
            });
        };
        if (kind == "voice"_L1 && m_network == "signal"_L1 && mime != "audio/aac"_L1) {
            // Signal's apps show a voice message only when it is AAC
            const QString aac = path + u".aac"_s;
            QPointer<BridgeClient> self(this);
            QThreadPool::globalInstance()->start([self, send, p, path, aac]() mutable {
                QString error;
                const bool ok = media::toAac(path, aac, &error);
                if (!ok)
                    qCWarning(lcBridge) << "voice message stays as recorded:" << error;
                QMetaObject::invokeMethod(qApp, [self, send, p, aac, ok]() mutable {
                    if (!self || !BridgedConnection::instance())
                        return;
                    if (ok) {
                        p.insert("path"_L1, aac);
                        p.insert("mime"_L1, u"audio/aac"_s);
                    }
                    send(p);
                });
            });
        } else {
            send(p);
        }
    } else if (method == "send_album"_L1) {
        QJsonArray files;
        for (const QVariant &v : params.value(u"files"_s).toList()) {
            const QString path = v.toMap().value(u"path"_s).toString();
            const QString mime = QMimeDatabase().mimeTypeForFile(path).name();
            files.append(QJsonObject{{"path"_L1, path}, {"mime"_L1, mime},
                                     {"width"_L1, v.toMap().value(u"width"_s).toInt()}, {"height"_L1, v.toMap().value(u"height"_s).toInt()},
                                     {"kind"_L1, mime.startsWith("video/"_L1) ? u"video"_s : u"image"_s}});
        }
        p.insert("files"_L1, files);
        p.insert("caption"_L1, params.value(u"caption"_s).toString());
        p.insert("reply_to"_L1, eventOf(params.value(u"reply_to"_s).toString()));
        conn->request(u"send_album"_s, p, done);
    } else if (method == "chat_mark_read"_L1) {
        p.insert("event"_L1, eventOf(params.value(u"up_to_message_id"_s).toString()));
        conn->request(u"read"_s, p, done);
    } else if (method == "chat_typing"_L1) {
        p.insert("typing"_L1, params.value(u"composing"_s).toBool() || params.value(u"recording"_s).toBool());
        conn->request(u"typing"_s, p, done);
    } else if (method == "message_react"_L1) {
        const QString emoji = params.value(u"emoji"_s).toString();
        p.insert("event"_L1, event);
        if (emoji.isEmpty()) {
            // taking back: the one of ours on it
            QString mineKey;
            for (const Sub &s : std::as_const(m_subs))
                for (const QJsonValue &v : s.events.value(event).value("reactions"_L1).toArray())
                    if (v.toObject().value("me"_L1).toBool())
                        mineKey = str(v.toObject(), "key"_L1);
            if (mineKey.isEmpty()) {
                if (reply)
                    reply({}, {});
                return;
            }
            p.insert("key"_L1, mineKey);
            p.insert("remove"_L1, true);
        } else {
            p.insert("key"_L1, emoji);
        }
        conn->request(u"react"_s, p, done);
    } else if (method == "message_edit"_L1) {
        p.insert("event"_L1, event);
        p.insert("text"_L1, params.value(u"text"_s).toString());
        conn->request(u"edit"_s, p, done);
    } else if (method == "send_retry"_L1) {
        QJsonArray events;
        for (const QString &id : retryIds(params))
            events.append(eventOf(id));
        p.insert("events"_L1, events);
        conn->request(u"retry"_s, p, done);
    } else if (method == "chat_takes"_L1) {
        conn->request(u"takes"_s, p, [reply](const QJsonObject &r, const QJsonObject &err) {
            if (reply)
                reply(r.toVariantMap(), err.isEmpty() ? QVariantMap() : errorMap(err));
        });
    } else if (method == "send_cancel"_L1) {
        p.insert("event"_L1, event);
        conn->request(u"cancel"_s, p, done);
    } else if (method == "message_revoke"_L1) {
        p.insert("event"_L1, event);
        conn->request(u"redact"_s, p, done);
    } else if (method == "message_delete"_L1 && can(u"delete_for_me"_s)) {
        p.insert("event"_L1, event);
        conn->request(u"delete_for_me"_s, p, done);
    } else if (method == "message_star"_L1 && can(u"star"_s)) {
        p.insert("event"_L1, event);
        p.insert("starred"_L1, params.value(u"starred"_s).toBool());
        conn->request(u"star"_s, p, done);
    } else if (method == "message_mark_played"_L1 && can(u"played"_s)) {
        p.insert("event"_L1, event);
        conn->request(u"played"_s, p, done);
    } else if (method == "session_update"_L1) {
        // for the whole daemon: online while the app is in front (WhatsApp),
        // or while one of Messenger's encrypted chats is on show; only then
        // do those tell us who's typing
        QJsonObject s{{"focused"_L1, params.value(u"focused"_s).toBool()}};
        const QString active = params.value(u"active_chat_id"_s).toString();
        if (BridgeClient *c = Bridges::instance() ? Bridges::instance()->forId(active) : nullptr) {
            s.insert("network"_L1, c->network());
            s.insert("room"_L1, c->roomOf(active));
        }
        conn->request(u"session"_s, s, done);
    } else if (method == "chat_pin"_L1 || method == "chat_archive"_L1) {
        const bool pin = method == "chat_pin"_L1;
        p.insert("tag"_L1, pin ? u"m.favourite"_s : u"m.lowpriority"_s);
        p.insert("on"_L1, params.value(pin ? u"pinned"_s : u"archived"_s).toBool());
        conn->request(u"tag"_s, p, done);
    } else if (method == "chat_block"_L1) {
        p.insert("block"_L1, params.value(u"blocked"_s).toBool());
        conn->request(u"block"_s, p, done);
    } else if (method == "chat_mute"_L1) {
        // muted: for duration_ms, or for good (0)
        qint64 until = 0;
        if (params.value(u"muted"_s).toBool()) {
            const qint64 ms = params.value(u"duration_ms"_s).toLongLong();
            until = ms > 0 ? QDateTime::currentMSecsSinceEpoch() + ms : -1;
        }
        p.insert("until"_L1, until);
        conn->request(u"mute"_s, p, done);
    } else if (method == "chat_mark_unread"_L1) {
        p.insert("unread"_L1, params.value(u"unread"_s, true).toBool());
        conn->request(u"mark_unread"_s, p, done);
    } else if (method == "message_forward"_L1) {
        // to chats of this network only (the dialog offers no others)
        QJsonArray rooms;
        for (const QVariant &c : params.value(u"chat_ids"_s).toList()) {
            const QString id = c.toString();
            if (id.startsWith(m_prefix + u':'))
                rooms.append(roomOf(id));
        }
        p.insert("event"_L1, event);
        p.insert("rooms"_L1, rooms);
        conn->request(u"forward"_s, p, done);
    } else if (method == "search_chats"_L1) {
        if (reply)
            reply({{u"chats"_s, searchChats(params.value(u"query"_s).toString(),
                                            std::clamp(params.value(u"limit"_s).toInt(), 1, 500))}},
                  {});
    } else if (method == "search_messages"_L1) {
        p.insert("text"_L1, params.value(u"query"_s).toString());
        p.insert("limit"_L1, std::clamp(params.value(u"limit"_s).toInt(), 1, 200));
        conn->request(u"search"_s, p, [this, reply](const QJsonObject &r, const QJsonObject &err) {
            if (!reply)
                return;
            if (!err.isEmpty()) {
                reply({}, errorMap(err));
                return;
            }
            QVariantList rows;
            for (const QJsonValue &v : r.value("events"_L1).toArray()) {
                v2::MessageRow row;
                fillMessage(v.toObject(), &row);
                rows << pb::toVariant(row);
            }
            reply({{u"messages"_s, rows}, {u"more"_s, false}}, {});
        });
    } else if (method == "chat_request_older"_L1) {
        requestOlder(room, reply);
    } else if (method == "media_download"_L1 || method == "media_stream"_L1 || method == "daemon_reconnect"_L1
               || method == "message_mark_played"_L1) {
        // the daemon keeps every file local already
        if (reply)
            reply({}, {});
    } else {
        if (reply)
            reply({}, errorMap(tr("%1 can't do that yet").arg(m_display), u"ERROR_CODE_UNIMPLEMENTED"_s));
    }
}

// ---------------------------------------------------------------- new chat

QVariantMap BridgeClient::personRow(const QJsonObject &p) const
{
    const QString room = str(p, "room"_L1);
    return {{u"id"_s, str(p, "id"_L1)},
            {u"name"_s, str(p, "name"_L1)},
            {u"avatar_path"_s, str(p, "avatar_path"_L1)},
            {u"chat_id"_s, room.isEmpty() ? QString() : chatKey(room)}};
}

void BridgeClient::findPeople(const QString &query)
{
    const quint64 gen = ++m_peopleGen;
    const QString q = query.trimmed();
    m_peopleError.clear();
    // the network's search only for a real query: two letters or more
    m_peopleSearching = q.size() >= 2;
    Q_EMIT peopleChanged();
    auto *conn = BridgedConnection::instance();
    conn->request(u"people"_s, {{"network"_L1, m_network}, {"query"_L1, q}, {"limit"_L1, 300}},
                  [this, gen](const QJsonObject &r, const QJsonObject &err) {
        if (gen != m_peopleGen)
            return;
        QVariantList known;
        if (err.isEmpty()) {
            for (const QJsonValue &v : r.value("people"_L1).toArray())
                known << personRow(v.toObject());
            m_groupCaps = r.value("group"_L1).toObject().toVariantMap();
        }
        // the network's results come after (its search waits for a typing pause)
        m_people = known;
        Q_EMIT peopleChanged();
    });
    m_peopleQuery = q;
    if (m_peopleSearching)
        m_peopleTimer.start();
    else
        m_peopleTimer.stop();
}

void BridgeClient::searchPeopleRemote()
{
    const quint64 gen = m_peopleGen;
    BridgedConnection::instance()->request(u"search_people"_s, {{"network"_L1, m_network}, {"query"_L1, withCountryCode(m_peopleQuery)}},
                  [this, gen](const QJsonObject &r, const QJsonObject &err) {
        if (gen != m_peopleGen)
            return;
        m_peopleSearching = false;
        if (!err.isEmpty()) {
            m_peopleError = str(err, "message"_L1);
        } else {
            QSet<QString> ids;
            for (const QVariant &v : std::as_const(m_people))
                ids.insert(v.toMap().value(u"id"_s).toString());
            for (const QJsonValue &v : r.value("people"_L1).toArray()) {
                QVariantMap row = personRow(v.toObject());
                if (ids.contains(row.value(u"id"_s).toString()))
                    continue;
                row.insert(u"remote"_s, true);
                m_people << row;
            }
        }
        Q_EMIT peopleChanged();
    });
}

void BridgeClient::startChat(const QString &userId)
{
    BridgedConnection::instance()->request(u"start_chat"_s, {{"network"_L1, m_network}, {"user"_L1, userId}},
                  [this](const QJsonObject &r, const QJsonObject &err) {
        if (!err.isEmpty()) {
            Q_EMIT chatStartFailed(str(err, "message"_L1));
            return;
        }
        openNewRoom(str(r, "room"_L1));
    });
}

void BridgeClient::createGroup(const QStringList &userIds, const QString &name)
{
    BridgedConnection::instance()->request(u"create_group"_s,
                                           {{"network"_L1, m_network},
                                            {"users"_L1, QJsonArray::fromStringList(userIds)},
                                            {"name"_L1, name.trimmed()}},
                                           [this](const QJsonObject &r, const QJsonObject &err) {
        if (!err.isEmpty()) {
            Q_EMIT chatStartFailed(str(err, "message"_L1));
            return;
        }
        openNewRoom(str(r, "room"_L1));
    });
}

void BridgeClient::openNewRoom(const QString &room)
{
    if (m_rooms.contains(room)) {
        Q_EMIT chatStarted(chatKey(room));
        return;
    }
    // a new room: into the list first, so the chat view finds it
    BridgedConnection::instance()->request(u"chat"_s, {{"network"_L1, m_network}, {"room"_L1, room}},
                                           [this, room](const QJsonObject &r, const QJsonObject &err) {
        if (!err.isEmpty()) {
            Q_EMIT chatStartFailed(str(err, "message"_L1));
            return;
        }
        const QJsonObject row = r.value("chat"_L1).isObject() ? r.value("chat"_L1).toObject() : r;
        m_rooms.insert(room, row);
        roomChanged(room);
        Q_EMIT chatStarted(chatKey(room));
    });
}

// lower case without accents, so "lukasz" finds "Łukasz"
static QString foldForSearch(const QString &s)
{
    QString out;
    const QString d = s.normalized(QString::NormalizationForm_KD);
    out.reserve(d.size());
    for (const QChar c : d) {
        if (c.category() == QChar::Mark_NonSpacing)
            continue;
        if (c == u'ł' || c == u'Ł')
            out += u'l';
        else
            out += c.toCaseFolded();
    }
    return out;
}

QVariantList BridgeClient::searchChats(const QString &query, int limit) const
{
    const QStringList words = foldForSearch(query).split(u' ', Qt::SkipEmptyParts);
    QList<QJsonObject> hits;
    for (const QJsonObject &room : std::as_const(m_rooms)) {
        const QString name = foldForSearch(str(room, "name"_L1));
        bool all = !words.isEmpty();
        for (const QString &w : words)
            all = all && name.contains(w);
        if (all)
            hits << room;
    }
    std::sort(hits.begin(), hits.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return num(a, "last_ts"_L1) > num(b, "last_ts"_L1);
    });
    QVariantList out;
    for (const QJsonObject &room : std::as_const(hits)) {
        if (out.size() >= limit)
            break;
        v2::ChatRow row;
        fillChat(room, &row);
        out << pb::toVariant(row); // the same shape a View row has
    }
    return out;
}

// ---------------------------------------------------------------- the list

Bridges::Bridges(QObject *parent)
    : QObject(parent)
{
    s_bridges = this;
    if (!BridgedConnection::instance())
        new BridgedConnection(this);
    m_clients << new BridgeClient(u"whatsapp"_s, u"WhatsApp"_s, u"wa"_s, this);
    m_clients << new BridgeClient(u"messenger"_s, u"Messenger"_s, u"fb"_s, this);
    m_clients << new BridgeClient(u"instagram"_s, u"Instagram"_s, u"ig"_s, this);
    m_clients << new BridgeClient(u"signal"_s, u"Signal"_s, u"sig"_s, this);
    // the bridge's made-up network, for tests and screenshots
    if (qEnvironmentVariableIntValue("KMESSAGING_BRIDGED_DEMO") == 1)
        m_clients << new BridgeClient(u"demo"_s, u"Demo"_s, u"demo"_s, this);
}

Bridges::~Bridges()
{
    // nothing finds the networks any more while they go
    if (s_bridges == this)
        s_bridges = nullptr;
    const auto clients = std::exchange(m_clients, {});
    qDeleteAll(clients);
}

Bridges *Bridges::create(QQmlEngine *engine, QJSEngine *)
{
    auto *b = s_bridges ? s_bridges : new Bridges(nullptr);
    QQmlEngine::setObjectOwnership(b, QQmlEngine::CppOwnership);
    for (BridgeClient *c : std::as_const(b->m_clients)) {
        c->setEngine(engine);
        QQmlEngine::setObjectOwnership(c, QQmlEngine::CppOwnership);
    }
    return b;
}

Bridges *Bridges::instance()
{
    return s_bridges;
}

QStringList Bridges::names() const
{
    QStringList out;
    for (BridgeClient *c : m_clients)
        out << c->network();
    return out;
}

BridgeClient *Bridges::client(const QString &network) const
{
    for (BridgeClient *c : m_clients)
        if (c->network() == network)
            return c;
    return nullptr;
}

BridgeClient *Bridges::forId(const QString &id) const
{
    for (BridgeClient *c : m_clients)
        if (id.startsWith(c->prefix() + u':'))
            return c;
    return nullptr;
}
