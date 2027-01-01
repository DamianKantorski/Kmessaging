// Android's side of Platform, and what else the app asks of it. The Java half
// is in android/app/java.
#pragma once

#include "platform.h"

#include <QColor>
#include <QUrl>

#include <memory>
#include <utility>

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
    QString crashFile() const override;

    // a chosen document copied into the cache under its name; its path, or ""
    static QString copyOf(const QUrl &document);
    // from the gallery, or with the camera (a picture or a film): picked()
    // follows, unless the user thinks better of it. false: no app for it
    static bool pickMedia();
    // a new version of the app, given to the system; updateSaid() follows
    enum UpdateSaid { Asked = 1, Refused, NotInstalled };
    static void installUpdate(const QString &path);
    static bool metered();
    static void keepLit(bool on);
    static bool shoot(bool film);
    // a picture, video or sound among the phone's own, in an album
    // "Kmessaging"; any other file among the downloads. On any thread
    static bool toGallery(const QString &path, const QString &mime);
    // in another app
    static void open(const QString &path, const QString &mime);

    static void notify(const QString &chat, const QString &title, const QString &body, const QString &avatar, bool sound);
    static void closeNotification(const QString &chat);
    // a code to type in another app, "" when it is over; that app, there or opened
    static void loginCode(const QString &title, const QString &body);
    static bool otherApp(const QString &packages, bool open);

    // the chat a notification asked for before anyone listened (the app was
    // started by it); from now on they are told by the signals
    QString listen();
    // before Qt's application object, when there is no window (CoreService.java)
    static void inService();
    // the app's font as large as the system's text, and as it is changed
    static void followTextSize();
    // the system's bars at the window's edges, in its colour
    static void colorBars(const QColor &color);
    // the system lets it work in the background as it likes; the system's own
    // question whether it may
    static bool leftAlone();
    static void askToBeLeftAlone();
    static QString ownBackgroundSwitch();
    static void openAppDetails();
    // the core is up: what notifications asked for is told, and the service
    // keeps it while the app is not on the screen
    static void ready();

Q_SIGNALS:
    // a notification tapped, or answered
    void picked(const QStringList &paths, bool shot);
    void updateSaid(int what, const QString &why);
    void chatAsked(const QString &chat);
    void answered(const QString &chat, const QString &text);

private:
    static AndroidPlatform *s_instance;
    std::unique_ptr<SecretStore> m_secrets;
    bool m_listened = false;
    QString m_asked;
    QList<std::pair<QString, QString>> m_answers;
    friend void tellChat(const QString &chat, const QString &text);
};
