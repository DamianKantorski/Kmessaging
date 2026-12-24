#include "secretservice.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QLoggingCategory>
#include <QMap>
#include <QTimer>

#include "secretservice_p.h"

Q_LOGGING_CATEGORY(lcSecrets, "kmessaging.secrets", QtInfoMsg)

using namespace Qt::StringLiterals;

namespace {

constexpr auto kService = "org.freedesktop.secrets"_L1;
// KWallet's name that D-Bus can start it by: it takes kService as it comes
// up, but no .service file says so
constexpr auto kKdeStarter = "org.kde.secretservicecompat"_L1;
constexpr auto kPath = "/org/freedesktop/secrets"_L1;
constexpr const char *kServiceIface = "org.freedesktop.Secret.Service";
constexpr const char *kCollectionIface = "org.freedesktop.Secret.Collection";
constexpr const char *kItemIface = "org.freedesktop.Secret.Item";
constexpr const char *kPromptIface = "org.freedesktop.Secret.Prompt";
// some wallets ask the user before they answer, not through a prompt
constexpr int kCallMs = 3 * 60 * 1000;
constexpr int kPromptMs = 5 * 60 * 1000;

SecretAttributes attributes(const QString &name)
{
    return {{u"application"_s, u"kmessaging"_s}, {u"name"_s, name}};
}

bool none(const QDBusObjectPath &p)
{
    return p.path().isEmpty() || p.path() == "/"_L1;
}

} // namespace

QDBusArgument &operator<<(QDBusArgument &a, const DBusSecret &s)
{
    a.beginStructure();
    a << s.session << s.parameters << s.value << s.contentType;
    a.endStructure();
    return a;
}

const QDBusArgument &operator>>(const QDBusArgument &a, DBusSecret &s)
{
    a.beginStructure();
    a >> s.session >> s.parameters >> s.value >> s.contentType;
    a.endStructure();
    return a;
}

SecretService::SecretService(const QDBusConnection &bus, QObject *parent)
    : QObject(parent)
    , m_bus(bus)
{
    qDBusRegisterMetaType<DBusSecret>();
    qDBusRegisterMetaType<SecretAttributes>();
}

bool SecretService::available() const
{
    QDBusConnectionInterface *i = m_bus.interface();
    if (!i)
        return false;
    if (i->isServiceRegistered(kService))
        return true;
    const QStringList startable = i->activatableServiceNames().value();
    return startable.contains(kService) || startable.contains(kKdeStarter);
}

void SecretService::wake(Then then)
{
    QDBusConnectionInterface *i = m_bus.interface();
    if (!i || i->isServiceRegistered(kService) || i->activatableServiceNames().value().contains(kService)) {
        then(); // there, or started by the first call
        return;
    }
    // whatever comes of it, the first call tells
    QDBusMessage m = QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s, u"/org/freedesktop/DBus"_s,
                                                    u"org.freedesktop.DBus"_s, u"StartServiceByName"_s);
    m.setArguments({QString(kKdeStarter), 0u});
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m, kCallMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, then] {
        w->deleteLater();
        then();
    });
}

// ---------------------------------------------------------------- one at a time

void SecretService::enqueue(std::function<void()> job)
{
    m_jobs.enqueue(std::move(job));
    if (!m_running) {
        m_running = true;
        QTimer::singleShot(0, this, [this] { m_jobs.dequeue()(); });
    }
}

void SecretService::finished()
{
    if (m_jobs.isEmpty())
        m_running = false;
    else
        QTimer::singleShot(0, this, [this] { m_jobs.dequeue()(); });
}

// ---------------------------------------------------------------- D-Bus

void SecretService::call(const QString &path, const char *interface, const char *method, const QVariantList &args,
                         Reply reply, Fail fail)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, path, QLatin1StringView(interface),
                                                    QLatin1StringView(method));
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m, kCallMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this,
            [w, method, reply = std::move(reply), fail = std::move(fail)] {
                w->deleteLater();
                if (w->isError()) {
                    qCWarning(lcSecrets) << method << "failed:" << w->error().name() << w->error().message();
                    fail();
                    return;
                }
                reply(w->reply());
            });
}

void SecretPrompt::completed(bool dismissed, const QDBusVariant &result)
{
    Q_EMIT done(dismissed, result.variant());
}

void SecretService::prompt(const QDBusObjectPath &path, std::function<void(const QVariant &)> done, Fail fail)
{
    if (none(path)) {
        done({});
        return;
    }
    auto *p = new SecretPrompt(this);
    // the first of: the user's answer, the call refused, too long
    const auto once = [p](std::function<void()> f) {
        if (p->settled)
            return;
        p->settled = true;
        p->deleteLater();
        f();
    };
    m_bus.connect(kService, path.path(), QLatin1StringView(kPromptIface), u"Completed"_s, p,
                  SLOT(completed(bool,QDBusVariant)));
    connect(p, &SecretPrompt::done, this, [once, done, fail](bool dismissed, const QVariant &result) {
        once([&] {
            if (dismissed)
                fail();
            else
                done(result);
        });
    });
    QTimer::singleShot(kPromptMs, p, [once, fail] { once(fail); });
    QPointer<SecretPrompt> guard(p);
    call(path.path(), kPromptIface, "Prompt", {QString()}, [](const QDBusMessage &) {}, [guard, once, fail] {
        if (guard)
            once(fail);
    });
}

void SecretService::open(Then then, Fail fail)
{
    wake([this, then, fail] { openSession(then, fail); });
}

void SecretService::openSession(Then then, Fail fail)
{
    // asked for anew each time: the wallet may have been restarted since
    call(kPath, kServiceIface, "OpenSession", {u"plain"_s, QVariant::fromValue(QDBusVariant(QString()))},
         [this, then, fail](const QDBusMessage &r) {
             m_session = r.arguments().value(1).value<QDBusObjectPath>();
             if (none(m_session)) {
                 fail();
                 return;
             }
             call(kPath, kServiceIface, "ReadAlias", {u"default"_s},
                  [this, then, fail](const QDBusMessage &r) {
                      const auto collection = r.arguments().value(0).value<QDBusObjectPath>();
                      if (!none(collection)) {
                          m_collection = collection.path();
                          unlockCollection(then, fail);
                          return;
                      }
                      // no wallet yet: the user is asked to make one
                      const QVariantMap props{{u"org.freedesktop.Secret.Collection.Label"_s, u"Default"_s}};
                      call(kPath, kServiceIface, "CreateCollection", {props, u"default"_s},
                           [this, then, fail](const QDBusMessage &r) {
                               const auto made = r.arguments().value(0).value<QDBusObjectPath>();
                               prompt(r.arguments().value(1).value<QDBusObjectPath>(),
                                      [this, made, then, fail](const QVariant &result) {
                                          m_collection = none(made) ? result.value<QDBusObjectPath>().path()
                                                                    : made.path();
                                          if (m_collection.size() < 2)
                                              fail();
                                          else
                                              unlockCollection(then, fail);
                                      },
                                      fail);
                           },
                           fail);
                  },
                  fail);
         },
         fail);
}

void SecretService::unlockCollection(Then then, Fail fail)
{
    // before any search: a locked wallet may answer that it has nothing
    const QList<QDBusObjectPath> what{QDBusObjectPath(m_collection)};
    call(kPath, kServiceIface, "Unlock", {QVariant::fromValue(what)},
         [this, then, fail](const QDBusMessage &r) {
             const auto unlocked = qdbus_cast<QList<QDBusObjectPath>>(r.arguments().value(0));
             const auto ask = r.arguments().value(1).value<QDBusObjectPath>();
             if (none(ask) && unlocked.isEmpty()) {
                 fail();
                 return;
             }
             prompt(ask, [then](const QVariant &) { then(); }, fail);
         },
         fail);
}

void SecretService::find(const QString &name, std::function<void(const QString &)> found, Fail fail)
{
    call(kPath, kServiceIface, "SearchItems", {QVariant::fromValue(attributes(name))},
         [this, found, fail](const QDBusMessage &r) {
             const auto unlocked = qdbus_cast<QList<QDBusObjectPath>>(r.arguments().value(0));
             if (!unlocked.isEmpty()) {
                 found(unlocked.first().path());
                 return;
             }
             const auto locked = qdbus_cast<QList<QDBusObjectPath>>(r.arguments().value(1));
             if (locked.isEmpty()) {
                 found({});
                 return;
             }
             // an item locked on its own, or in another collection
             const QDBusObjectPath item = locked.first();
             call(kPath, kServiceIface, "Unlock", {QVariant::fromValue(QList<QDBusObjectPath>{item})},
                  [this, item, found, fail](const QDBusMessage &r) {
                      prompt(r.arguments().value(1).value<QDBusObjectPath>(),
                             [item, found](const QVariant &) { found(item.path()); }, fail);
                  },
                  fail);
         },
         fail);
}

// ---------------------------------------------------------------- the calls

void SecretService::readNow(const QString &name, ReadDone done)
{
    const Fail fail = [done] { done(Failed, {}); };
    open([this, name, done, fail] {
        find(name, [this, done, fail](const QString &item) {
            if (item.isEmpty()) {
                done(Missing, {});
                return;
            }
            call(item, kItemIface, "GetSecret", {QVariant::fromValue(m_session)},
                 [done](const QDBusMessage &r) {
                     done(Found, qdbus_cast<DBusSecret>(r.arguments().value(0)).value);
                 },
                 fail);
        }, fail);
    }, fail);
}

void SecretService::read(const QString &name, ReadDone done)
{
    enqueue([this, name, done] {
        readNow(name, [this, done](Status s, const QByteArray &value) {
            done(s, value);
            finished();
        });
    });
}

void SecretService::store(const QString &name, const QString &label, const QByteArray &value, Done done)
{
    enqueue([this, name, label, value, done] {
        const auto end = [this, done](bool ok) {
            done(ok);
            finished();
        };
        const Fail fail = [end] { end(false); };
        open([this, name, label, value, end, fail] {
            const QVariantMap props{
                {u"org.freedesktop.Secret.Item.Label"_s, label},
                {u"org.freedesktop.Secret.Item.Attributes"_s, QVariant::fromValue(attributes(name))}};
            const DBusSecret secret{m_session, {}, value, u"application/octet-stream"_s};
            call(m_collection, kCollectionIface, "CreateItem", {props, QVariant::fromValue(secret), true},
                 [this, name, value, end, fail](const QDBusMessage &r) {
                     prompt(r.arguments().value(1).value<QDBusObjectPath>(),
                            [this, name, value, end](const QVariant &) {
                                readNow(name, [end, value](Status s, const QByteArray &back) {
                                    end(s == Found && back == value);
                                });
                            },
                            fail);
                 },
                 fail);
        }, fail);
    });
}

void SecretService::remove(const QString &name, Done done)
{
    enqueue([this, name, done] {
        const auto end = [this, done](bool ok) {
            done(ok);
            finished();
        };
        const Fail fail = [end] { end(false); };
        open([this, name, end, fail] {
            find(name, [this, end, fail](const QString &item) {
                if (item.isEmpty()) {
                    end(true);
                    return;
                }
                call(item, kItemIface, "Delete", {}, [this, end, fail](const QDBusMessage &r) {
                    prompt(r.arguments().value(0).value<QDBusObjectPath>(), [end](const QVariant &) { end(true); },
                           fail);
                }, fail);
            }, fail);
        }, fail);
    });
}
