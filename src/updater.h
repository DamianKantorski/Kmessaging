#pragma once

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;
class QFile;
class QTimer;

// Updates of the Windows install and of the AppImage, from the releases on
// GitHub (stable: full releases; dev: pre-releases), each file checked
// against the Ed25519 signature beside it (update/updatesig.h).
//
// Found newer: downloaded in the background, then Ready; it goes in when the
// app quits, or at once by restartAndUpdate(). The AppImage replaces its own
// file (the running one keeps the old inode); on Windows the update service
// (kmessaging-update.exe, run as SYSTEM, started on demand like browsers'
// maintenance services) checks the signature again itself and runs the
// installer silently, so no UAC prompt is needed.
//
// The .deb and the Arch package: downloaded the same way, into the app's own
// cache folder, and installed only when asked (restartAndUpdate), for the
// system wants the administrator's password: pkexec runs our package-update
// (update/packageupdate.cpp), which checks the signature again and calls apt
// or pacman. Then the bridge daemon and the app start again. Each package
// follows its own flavour: the two install side by side.
//
// The portable Windows folder: the zip is unpacked inside it, and its files
// change places with the old ones as the app quits (update/folderupdate.h);
// the folder has to be writable.
//
// Android: the package is downloaded to the app's own folder, by itself only
// over a connection that costs nothing, and given to the system when asked
// (android: UpdateReceiver.java), which takes it only from the key this one is
// signed with (android/sign.sh) and ends the app for it.
//
// Builds without a public key do not update themselves: supported is false,
// with the reason.
class Updater : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(QString unsupportedReason READ unsupportedReason CONSTANT)
    Q_PROPERTY(bool automatic READ automatic WRITE setAutomatic NOTIFY automaticChanged)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString availableVersion READ availableVersion NOTIFY stateChanged)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QDateTime lastCheck READ lastCheck NOTIFY stateChanged)
    Q_PROPERTY(QString releaseUrl READ releaseUrl NOTIFY stateChanged)
    // this is the dev flavour
    Q_PROPERTY(bool dev READ dev CONSTANT)
    // the development versions (pre-releases) too, not only the stable ones;
    // the newest of what is followed is installed, the other flavour's too:
    // the app then goes over to it (its accounts moved, this install removed)
    Q_PROPERTY(bool devChannel READ devChannel WRITE setDevChannel NOTIFY devChannelChanged)
    // what was found: a development version; the other flavour
    Q_PROPERTY(bool availableDev READ availableDev NOTIFY stateChanged)
    Q_PROPERTY(bool switching READ switching NOTIFY stateChanged)
    // installing asks for the administrator's password, and waits for a click
    // (an Android package: for the user's word alone)
    Q_PROPERTY(bool asksPassword READ asksPassword CONSTANT)
    Q_PROPERTY(bool onPhone READ onPhone CONSTANT)
    // the other flavour's bridge daemon accounts (WhatsApp, Messenger,
    // Instagram) on this computer, to import by hand (Settings > Updates)
    Q_PROPERTY(QString otherName READ otherName CONSTANT)
    Q_PROPERTY(bool otherHasAccounts READ otherHasAccounts NOTIFY accountsChanged)
    Q_PROPERTY(bool hasOwnAccounts READ hasOwnAccounts NOTIFY accountsChanged)

public:
    enum State { Idle, Checking, UpToDate, Downloading, Verifying, Ready, Failed, Installing };
    Q_ENUM(State)

    // (no default parent: QML would make one of its own with it, a second
    // one, instead of asking create())
    explicit Updater(QObject *parent);
    ~Updater() override;
    static Updater *create(QQmlEngine *, QJSEngine *);

    bool supported() const { return m_kind != None; }
    QString unsupportedReason() const { return m_reason; }
    bool automatic() const { return m_automatic; }
    void setAutomatic(bool on);
    State state() const { return m_state; }
    QString availableVersion() const { return m_version; }
    QString currentVersion() const;
    double progress() const { return m_progress; }
    QString error() const { return m_error; }
    QDateTime lastCheck() const { return m_lastCheck; }
    QString releaseUrl() const { return m_releaseUrl; }
    bool dev() const;
    bool devChannel() const { return m_devChannel; }
    void setDevChannel(bool on);
    bool availableDev() const { return m_availableDev; }
    bool switching() const { return m_switching; }
    bool asksPassword() const { return m_kind == Deb || m_kind == Pacman || m_kind == Apk; }
    bool onPhone() const { return m_kind == Apk; }

    // once, at start: what the other flavour left when it went over to this
    // one (its bridge daemon's accounts, its autostart entry)
    static void takeOverFromOther();

    QString otherName() const;
    bool otherHasAccounts() const;
    bool hasOwnAccounts() const;
    // looked at again (the settings page shown)
    Q_INVOKABLE void refreshAccounts() { Q_EMIT accountsChanged(); }
    // the other flavour's accounts made this one's (this one's kept aside),
    // at once: the app starts again for it
    Q_INVOKABLE void importOtherAccounts();
    // `program --after <this pid>`: started again once this one is gone
    static void startAfterExit(const QString &program);

    // look now (and download what is found), automatic or not
    Q_INVOKABLE void check();
    // quit, put the update in and start the new version
    Q_INVOKABLE void restartAndUpdate();

Q_SIGNALS:
    void automaticChanged();
    void devChannelChanged();
    void accountsChanged();
    void stateChanged();
    void progressChanged();

private:
    enum Kind { None, AppImage, WindowsService, Portable, Deb, Pacman, Apk };

    void setState(State s, const QString &error = {});
    void onReleases(QNetworkReply *reply);
    void fetchSignature();
    void fetchFile();
    void verifyDownloaded();
    void cleanOld();
    void installPackage();
    // at quit: the AppImage swapped, or the service started
    bool install(bool restart);
    QString downloadPath() const;

    Kind m_kind = None;
    QString m_reason;
    bool m_automatic = true;
    bool m_devChannel = false;
    bool m_availableDev = false;
    bool m_switching = false;
    State m_state = Idle;
    QString m_version;
    QString m_error;
    double m_progress = 0;
    QDateTime m_lastCheck;
    QString m_releaseUrl;

    // the asset found
    QString m_assetName;
    QUrl m_assetUrl;
    QUrl m_sigUrl;
    qint64 m_assetSize = 0;
    QByteArray m_signature;

    QNetworkAccessManager *m_net = nullptr;
    QPointer<QNetworkReply> m_reply;
    QFile *m_out = nullptr;
    QTimer *m_timer = nullptr;
    bool m_installed = false;
    bool m_restart = false;
};
