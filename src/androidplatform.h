// Android's side of Platform, and what else the app asks of it. The Java half
// is in android/app/java.
#pragma once

#include "platform.h"

#include <QUrl>

#include <memory>

class AndroidPlatform : public QObject, public Platform
{
    Q_OBJECT

public:
    AndroidPlatform();
    ~AndroidPlatform() override;
    static AndroidPlatform *instance() { return s_instance; }

    // AES in the phone's keystore
    SecretStore *secrets() override { return m_secrets.get(); }
    // the system's WebView
    bool hasWebLogin() const override { return true; }
    WebLogin *openWebLogin(const QByteArray &request, QObject *parent) override;
    // the service lets go of the bridge it held while there was no app
    void beforeBridge() override;
    QString crashFile() const override;

    // a chosen document copied into the cache under its name; its path, or ""
    static QString copyOf(const QUrl &document);
    // in another app
    static void open(const QString &path, const QString &mime);

    static void notify(const QString &chat, const QString &title, const QString &body, const QString &avatar, bool sound);
    static void closeNotification(const QString &chat);

    // the chat a notification asked for before anyone listened (the app was
    // started by it); from now on they are told by the signals
    QString listen();

Q_SIGNALS:
    // a notification tapped, or answered
    void chatAsked(const QString &chat);
    void answered(const QString &chat, const QString &text);

private:
    static AndroidPlatform *s_instance;
    std::unique_ptr<SecretStore> m_secrets;
    bool m_listened = false;
    QString m_asked;
    friend void tellChat(const QString &chat, const QString &text);
};
