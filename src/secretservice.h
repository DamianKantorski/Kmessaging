// The desktop's wallet over D-Bus: the Secret Service, which KWallet and
// GNOME Keyring both speak. Small secrets by name, each kept as an item of
// the default collection with the attributes {application: kmessaging, name}.
//
// Nothing blocks: the wallet may ask the user for its password first. Calls
// run one after another, so a removal and a store of one name keep their
// order. The secret goes over the session bus, which only the user's own
// programs reach (the protocol's "plain" session).
#pragma once

#include <QByteArray>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QObject>
#include <QQueue>

#include <functional>

class QDBusMessage;

class SecretService : public QObject
{
    Q_OBJECT

public:
    enum Status {
        Found,
        Missing,   // the wallet is open and has no such secret
        Failed,    // no wallet, or not opened: says nothing about the secret
    };
    using ReadDone = std::function<void(Status, const QByteArray &value)>;
    using Done = std::function<void(bool ok)>;

    explicit SecretService(const QDBusConnection &bus, QObject *parent = nullptr);

    // a wallet runs, or D-Bus can start one
    bool available() const;

    void read(const QString &name, ReadDone done);
    // true only once the value was read back the same
    void store(const QString &name, const QString &label, const QByteArray &value, Done done);
    // true when it is gone (or never was there)
    void remove(const QString &name, Done done);

private:
    using Reply = std::function<void(const QDBusMessage &)>;
    using Fail = std::function<void()>;
    using Then = std::function<void()>;

    void enqueue(std::function<void()> job);
    void finished();
    void call(const QString &path, const char *interface, const char *method, const QVariantList &args, Reply reply,
              Fail fail);
    // the wallet's own question to the user, if it has one ("/": none)
    void prompt(const QDBusObjectPath &path, std::function<void(const QVariant &result)> done, Fail fail);
    // the wallet running, then done
    void wake(Then then);
    // a session, and the default collection there and open
    void open(Then then, Fail fail);
    void openSession(Then then, Fail fail);
    void unlockCollection(Then then, Fail fail);
    // the item's path, empty when there is none
    void find(const QString &name, std::function<void(const QString &path)> found, Fail fail);
    void readNow(const QString &name, ReadDone done);

    QDBusConnection m_bus;
    QDBusObjectPath m_session;
    QString m_collection;
    QQueue<std::function<void()>> m_jobs;
    bool m_running = false;
};
