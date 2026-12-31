// What the core (kmcore: the networks, their data, what is sent) asks of the
// system it runs on. A computer's answers are in desktopplatform.cpp; with none
// set, everything here is politely missing and the core works without it.
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

// small secrets by name, in the system's own store (a wallet, a keystore)
class SecretStore
{
public:
    enum Status {
        Found,
        Missing, // the store is open and has no such secret
        Failed,  // no store, or not opened: says nothing about the secret
    };

    virtual ~SecretStore() = default;
    virtual bool available() const { return true; }
    virtual void read(const QString &name, std::function<void(Status, const QByteArray &)> done) = 0;
    // true only once the value was read back the same
    virtual void store(const QString &name, const QString &label, const QByteArray &value, std::function<void(bool)> done) = 0;
    virtual void remove(const QString &name) = 0;
};

// a network's login page in a window of its own; asked and answered in the
// lines of weblogin/request.h
class WebLogin : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

Q_SIGNALS:
    // once: what it answered, and what went wrong when that is empty
    void finished(const QByteArray &answer, const QString &trouble);
};

class Platform
{
public:
    virtual ~Platform() = default;

    static Platform &get();
    // before anything of the core is made; stays the caller's
    static void set(Platform *platform);

    // null: there is no such store. Stays the platform's
    virtual SecretStore *secrets() { return nullptr; }

    virtual bool hasWebLogin() const { return false; }
    // deleting it closes the window
    virtual WebLogin *openWebLogin(const QByteArray &request, QObject *parent)
    {
        Q_UNUSED(request)
        Q_UNUSED(parent)
        return nullptr;
    }

    // starting with the session. What is only asked for can't be read back
    // (Flatpak's portal): the settings then remember it
    virtual bool autostartOnlyAsked() const { return false; }
    virtual bool autostart() const { return false; }
    virtual bool setAutostart(bool on)
    {
        Q_UNUSED(on)
        return false;
    }
    virtual QString autostartPlace() const { return {}; }

    // where the bridge's library may be, the likeliest first; a bare name is
    // looked for by the system
    virtual QStringList bridgeLibraries() const { return {QStringLiteral("libkmbridge.so")}; }
    // before the bridge first starts
    virtual void beforeBridge() {}
    // it runs; a function of its library, to know its code by
    virtual void bridgeStarted(const void *function) { Q_UNUSED(function) }
    // gets what the bridge says when it dies; empty: nothing kept
    virtual QString crashFile() const { return {}; }
};
