// The keys of the accounts' databases (Telegram's, Session's) in the
// system's store (Platform::secrets: a desktop's wallet) instead of on the disk beside them: an option, off by
// default (Settings, Storage). Each client moves its own key when the option
// changes; a file in the account's folder (kMarker) names the wallet's entry
// that has the key, so that a wallet that is closed or gone is never taken for
// a database without a key. Every database has an entry of its own: one set
// aside keeps its key when a new one is made.
//
// Not on Windows (yet): available is false there.
#pragma once

#include <QByteArray>
#include <QObject>
#include <QQmlEngine>

#include <functional>

class SecretStore;

class KeyWallet : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool available READ available CONSTANT)
    // what the user wants; whether a key is there each client says itself
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    // why the last move of a key failed, or empty
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    enum Status { Found, Missing, Failed };

    explicit KeyWallet(QObject *parent);
    ~KeyWallet() override;
    static KeyWallet *create(QQmlEngine *, QJSEngine *);
    static KeyWallet *instance();

    static constexpr const char *kMarker = "/key-in-wallet";

    bool available() const { return m_available; }
    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    QString error() const { return m_error; }
    void setError(const QString &e);

    // name: an entry's, from newEntry()
    void read(const QString &name, std::function<void(Status, const QByteArray &)> done);
    // ok only when the wallet gave the same key back
    void store(const QString &name, const QByteArray &key, std::function<void(bool ok)> done);
    void remove(const QString &name);

    static QByteArray newKey();
    // "telegram-3f…": what for, and which of them
    static QString newEntry(const QString &what);
    // the entry an account's folder names, empty when its key is not in the
    // wallet
    static QString entryOf(const QString &dir);
    // false when it could not be written; empty: the marker goes
    static bool setEntry(const QString &dir, const QString &name);

Q_SIGNALS:
    void enabledChanged();
    void errorChanged();

private:
    SecretStore *m_secrets = nullptr;
    bool m_available = false;
    bool m_enabled = false;
    QString m_error;
};
