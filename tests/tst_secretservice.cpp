// Against a stand-in wallet on a bus of the test's own (dbus-run-session), or,
// with KMESSAGING_TEST_REAL_WALLET=1, the wallet that runs on the bus.
#include "secretservice.h"
#include "secretservice_p.h"

#include <QDBusContext>
#include <QDBusMetaType>
#include <QTest>

#include <optional>

using namespace Qt::StringLiterals;

namespace {
const QString kRoot = u"/org/freedesktop/secrets"_s;
const QString kLogin = kRoot + u"/collection/login"_s;
const QString kItem = kLogin + u"/1"_s;
const QString kPrompt = kRoot + u"/prompt/1"_s;
}

// one collection, one item: what the wallet does is set by the test
struct Wallet {
    bool exists = true;
    bool locked = false;
    bool dismiss = false;      // the user closes the password question
    bool garble = false;       // keeps something else than it was given
    int prompts = 0;
    std::optional<QByteArray> value;
    SecretAttributes attributes;
    enum { Unlock, Create } asked = Unlock;
};

class FakeService : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Secret.Service")
public:
    Wallet *w = nullptr;
public Q_SLOTS:
    QDBusVariant OpenSession(const QString &, const QDBusVariant &, QDBusObjectPath &session)
    {
        session = QDBusObjectPath(kRoot + u"/session/1"_s);
        return QDBusVariant(QString());
    }
    QDBusObjectPath ReadAlias(const QString &) { return QDBusObjectPath(w->exists ? kLogin : u"/"_s); }
    QDBusObjectPath CreateCollection(const QVariantMap &, const QString &, QDBusObjectPath &prompt)
    {
        w->asked = Wallet::Create;
        prompt = QDBusObjectPath(kPrompt);
        return QDBusObjectPath(u"/"_s);
    }
    QList<QDBusObjectPath> Unlock(const QList<QDBusObjectPath> &what, QDBusObjectPath &prompt)
    {
        w->asked = Wallet::Unlock;
        prompt = QDBusObjectPath(w->locked ? kPrompt : u"/"_s);
        return w->locked ? QList<QDBusObjectPath>() : what;
    }
    QList<QDBusObjectPath> SearchItems(const SecretAttributes &a, QList<QDBusObjectPath> &locked)
    {
        locked.clear();
        // a locked wallet says it has nothing, as KWallet may
        if (w->locked || !w->value || a != w->attributes)
            return {};
        return {QDBusObjectPath(kItem)};
    }
};

class FakeCollection : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Secret.Collection")
public:
    Wallet *w = nullptr;
public Q_SLOTS:
    QDBusObjectPath CreateItem(const QVariantMap &props, const DBusSecret &secret, bool, QDBusObjectPath &prompt)
    {
        w->attributes = qdbus_cast<SecretAttributes>(props.value(u"org.freedesktop.Secret.Item.Attributes"_s));
        w->value = w->garble ? QByteArray("?") : secret.value;
        prompt = QDBusObjectPath(u"/"_s);
        return QDBusObjectPath(kItem);
    }
};

class FakeItem : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Secret.Item")
public:
    Wallet *w = nullptr;
public Q_SLOTS:
    DBusSecret GetSecret(const QDBusObjectPath &session)
    {
        return {session, {}, w->value.value_or(QByteArray()), u"application/octet-stream"_s};
    }
    QDBusObjectPath Delete()
    {
        w->value.reset();
        return QDBusObjectPath(u"/"_s);
    }
};

class FakePrompt : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Secret.Prompt")
public:
    Wallet *w = nullptr;
public Q_SLOTS:
    void Prompt(const QString &)
    {
        ++w->prompts;
        if (!w->dismiss) {
            w->locked = false;
            w->exists = true;
        }
        Q_EMIT Completed(w->dismiss, QDBusVariant(QVariant::fromValue(QDBusObjectPath(kLogin))));
    }
Q_SIGNALS:
    void Completed(bool dismissed, const QDBusVariant &result);
};

class TestSecretService : public QObject
{
    Q_OBJECT

    const bool m_real = qEnvironmentVariableIntValue("KMESSAGING_TEST_REAL_WALLET") == 1;
    Wallet m_wallet;
    FakeService m_service;
    FakeCollection m_collection;
    FakeItem m_item;
    FakePrompt m_prompt;
    std::unique_ptr<SecretService> m_secrets;
    // binary, zeros included, as keys are
    const QByteArray m_key = QByteArray::fromHex("00ff10") + QByteArray(29, '\x07');

    std::pair<int, QByteArray> read(const QString &name = u"test"_s)
    {
        int status = -1;
        QByteArray value;
        m_secrets->read(name, [&](SecretService::Status s, const QByteArray &v) {
            status = s;
            value = v;
        });
        (void)QTest::qWaitFor([&] { return status >= 0; }, 10000);
        return {status, value};
    }
    bool store(const QByteArray &value)
    {
        int ok = -1;
        m_secrets->store(u"test"_s, u"Kmessaging test"_s, value, [&](bool r) { ok = r; });
        (void)QTest::qWaitFor([&] { return ok >= 0; }, 10000);
        return ok == 1;
    }
    bool remove()
    {
        int ok = -1;
        m_secrets->remove(u"test"_s, [&](bool r) { ok = r; });
        (void)QTest::qWaitFor([&] { return ok >= 0; }, 10000);
        return ok == 1;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(QDBusConnection::sessionBus().isConnected());
        m_secrets = std::make_unique<SecretService>(QDBusConnection::sessionBus());
        if (m_real)
            return;
        // (a machine with a wallet installed would have D-Bus start it)
        if (!m_secrets->available())
            QCOMPARE(read().first, int(SecretService::Failed));
        qDBusRegisterMetaType<QList<QDBusObjectPath>>();
        // its own connection: what one connection calls on itself skips the bus
        QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"wallet"_s);
        m_service.w = m_collection.w = m_item.w = m_prompt.w = &m_wallet;
        const auto all = QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals;
        QVERIFY(bus.registerObject(kRoot, &m_service, all));
        QVERIFY(bus.registerObject(kLogin, &m_collection, all));
        QVERIFY(bus.registerObject(kItem, &m_item, all));
        QVERIFY(bus.registerObject(kPrompt, &m_prompt, all));
        QVERIFY(bus.registerService(u"org.freedesktop.secrets"_s));
    }
    void init() { m_wallet = {}; }

    void storeReadRemove()
    {
        QVERIFY(m_secrets->available());
        QCOMPARE(read().first, int(SecretService::Missing));
        QVERIFY(store(m_key));
        QCOMPARE(read(), std::pair(int(SecretService::Found), m_key));
        QCOMPARE(read(u"other"_s).first, int(SecretService::Missing));
        QVERIFY(store("second")); // in place of the first
        QCOMPARE(read(), std::pair(int(SecretService::Found), QByteArray("second")));
        QVERIFY(remove());
        QCOMPARE(read().first, int(SecretService::Missing));
        QVERIFY(remove()); // nothing there: fine
    }

    // started without waiting: still in this order
    void inOrder()
    {
        QStringList log;
        m_secrets->store(u"test"_s, u"t"_s, "a", [&](bool) { log << u"store a"_s; });
        m_secrets->remove(u"test"_s, [&](bool) { log << u"remove"_s; });
        m_secrets->store(u"test"_s, u"t"_s, "b", [&](bool) { log << u"store b"_s; });
        const auto last = read();
        QCOMPARE(log, (QStringList{u"store a"_s, u"remove"_s, u"store b"_s}));
        QCOMPARE(last, std::pair(int(SecretService::Found), QByteArray("b")));
        QVERIFY(remove());
    }

    void unlocks()
    {
        if (m_real)
            QSKIP("the stand-in's only");
        QVERIFY(store(m_key));
        m_wallet.locked = true;
        QCOMPARE(read(), std::pair(int(SecretService::Found), m_key));
        QCOMPARE(m_wallet.prompts, 1);
    }

    // "not opened" must never look like "not there": a new key would be made
    // over a database that has one
    void dismissedIsNotMissing()
    {
        if (m_real)
            QSKIP("the stand-in's only");
        QVERIFY(store(m_key));
        m_wallet.locked = true;
        m_wallet.dismiss = true;
        QCOMPARE(read().first, int(SecretService::Failed));
        QVERIFY(!store("other"));
        QCOMPARE(m_wallet.value, m_key);
        QVERIFY(!remove());
        // and the next try, with the password, works
        m_wallet.dismiss = false;
        QCOMPARE(read(), std::pair(int(SecretService::Found), m_key));
    }

    void makesTheFirstWallet()
    {
        if (m_real)
            QSKIP("the stand-in's only");
        m_wallet.exists = false;
        QVERIFY(store(m_key));
        QCOMPARE(m_wallet.prompts, 1);
        QCOMPARE(read(), std::pair(int(SecretService::Found), m_key));
    }

    void storeChecksWhatWasKept()
    {
        if (m_real)
            QSKIP("the stand-in's only");
        m_wallet.garble = true;
        QVERIFY(!store(m_key));
    }
};

QTEST_GUILESS_MAIN(TestSecretService)
#include "tst_secretservice.moc"
