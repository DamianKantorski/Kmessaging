#include "desktopplatform.h"

#include "autostart.h"
#include "bridge/olddaemon.h"
#include "crashwatch.h"

#include <QCoreApplication>
#include <QProcess>
#include <QStandardPaths>

#ifndef Q_OS_WIN
#include "secretservice.h"
#endif

using namespace Qt::StringLiterals;

namespace
{
#ifndef Q_OS_WIN
// the desktop's wallet
class Wallet : public SecretStore
{
public:
    Wallet() : m_service(QDBusConnection::sessionBus()) {}
    bool available() const override { return m_service.available(); }

    void read(const QString &name, std::function<void(Status, const QByteArray &)> done) override
    {
        m_service.read(name, [done = std::move(done)](SecretService::Status s, const QByteArray &v) {
            done(s == SecretService::Found ? Found : s == SecretService::Missing ? Missing : Failed, v);
        });
    }
    void store(const QString &name, const QString &label, const QByteArray &value, std::function<void(bool)> done) override
    {
        m_service.store(name, label, value, std::move(done));
    }
    void remove(const QString &name) override
    {
        m_service.remove(name, [](bool) {});
    }

private:
    SecretService m_service;
};
#endif

QString webLoginExe()
{
    // beside the app, as every package has it
    return QStandardPaths::findExecutable(QStringLiteral(KMESSAGING_EXE "-weblogin"), {QCoreApplication::applicationDirPath()});
}

// kmessaging-weblogin, a program beside this one
class WebLoginProcess : public WebLogin
{
public:
    WebLoginProcess(const QByteArray &request, QObject *parent)
        : WebLogin(parent)
    {
        m_process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        connect(&m_process, &QProcess::finished, this, [this] { end(); });
        connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart)
                end();
        });
        m_process.start(webLoginExe(), {});
        m_process.write(request);
        m_process.closeWriteChannel();
    }
    ~WebLoginProcess() override
    {
        m_process.disconnect(this);
        m_process.kill();
        m_process.waitForFinished(1000);
    }

private:
    void end() { Q_EMIT finished(m_process.readAllStandardOutput(), m_process.errorString()); }

    QProcess m_process;
};
}

DesktopPlatform::DesktopPlatform()
{
#ifndef Q_OS_WIN
    m_secrets = std::make_unique<Wallet>();
#endif
}

DesktopPlatform::~DesktopPlatform() = default;

bool DesktopPlatform::hasWebLogin() const
{
    return !webLoginExe().isEmpty();
}

WebLogin *DesktopPlatform::openWebLogin(const QByteArray &request, QObject *parent)
{
    return new WebLoginProcess(request, parent);
}

bool DesktopPlatform::autostartOnlyAsked() const
{
    return Autostart::inFlatpak();
}

bool DesktopPlatform::autostart() const
{
    return Autostart::enabled();
}

bool DesktopPlatform::setAutostart(bool on)
{
    return Autostart::setEnabled(on);
}

QString DesktopPlatform::autostartPlace() const
{
    return Autostart::entryPath();
}

// beside the app (Windows, one's own build), or in the app's folder in lib
// (the packages, the AppImage)
QStringList DesktopPlatform::bridgeLibraries() const
{
#ifdef Q_OS_WIN
    const QString name = u"" KMESSAGING_EXE "-bridge.dll"_s;
#else
    const QString name = u"libkmbridge.so"_s;
#endif
#ifdef KMESSAGING_IS_DEV
    // another one, to try something
    if (const QString own = qEnvironmentVariable("KMESSAGING_BRIDGE"); !own.isEmpty())
        return {own};
#endif
    const QString here = QCoreApplication::applicationDirPath();
    return {here + u'/' + name, here + u"/../lib/" KMESSAGING_EXE "/"_s + name};
}

void DesktopPlatform::beforeBridge()
{
    olddaemon::stop(QStringLiteral(KMESSAGING_BRIDGED));
    // the other flavour's (stable, dev) has other data, but nobody to show it
    // to: the two apps never run at once, and its own starts it
    olddaemon::stop(QStringLiteral(KMESSAGING_OTHER_BRIDGED));
}

void DesktopPlatform::bridgeStarted(const void *function)
{
    crashwatch::withGo(function);
}

QString DesktopPlatform::crashFile() const
{
    return crashwatch::file();
}
