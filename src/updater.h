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
// Distribution packages (deb, Arch), the portable zip and builds without a
// public key do not update themselves: supported is false, with the reason.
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

public:
    enum State { Idle, Checking, UpToDate, Downloading, Verifying, Ready, Failed };
    Q_ENUM(State)

    explicit Updater(QObject *parent = nullptr);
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

    // look now (and download what is found), automatic or not
    Q_INVOKABLE void check();
    // quit, put the update in and start the new version
    Q_INVOKABLE void restartAndUpdate();

Q_SIGNALS:
    void automaticChanged();
    void stateChanged();
    void progressChanged();

private:
    enum Kind { None, AppImage, WindowsService };

    void setState(State s, const QString &error = {});
    void onReleases(QNetworkReply *reply);
    void fetchSignature();
    void fetchFile();
    void verifyDownloaded();
    void cleanOld();
    // at quit: the AppImage swapped, or the service started
    bool install(bool restart);
    QString downloadPath() const;

    Kind m_kind = None;
    QString m_reason;
    bool m_automatic = true;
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
