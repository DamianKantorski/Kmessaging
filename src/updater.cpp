#include "updater.h"

#include "update/updatesig.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <cstdio>
#endif

using namespace Qt::StringLiterals;

Q_LOGGING_CATEGORY(lcUpdate, "kmessaging.update")

namespace {

Updater *s_updater = nullptr;

#ifndef KMESSAGING_UPDATE_REPO
#define KMESSAGING_UPDATE_REPO "DamianKantorski/Kmessaging"
#endif

// the name the release files start with: Kmessaging, Kmessaging-dev
QString packageBase()
{
    return QStringLiteral(KMESSAGING_PACKAGE_BASE);
}

// the dev flavour takes pre-releases, the stable one full releases
constexpr bool kDev =
#ifdef KMESSAGING_IS_DEV
    true;
#else
    false;
#endif

constexpr int kFirstCheckMs = 60 * 1000;
constexpr int kEveryMs = 6 * 60 * 60 * 1000;

QSettings store()
{
    return QSettings(QStringLiteral("kmessaging"), QStringLiteral("settings"));
}

#ifdef Q_OS_WIN
const wchar_t *serviceName()
{
    return L"" KMESSAGING_UPDATE_SERVICE;
}

struct ScHandle
{
    SC_HANDLE h = nullptr;
    ScHandle(SC_HANDLE handle) : h(handle) { }
    ~ScHandle()
    {
        if (h)
            CloseServiceHandle(h);
    }
    operator SC_HANDLE() const { return h; }
};

// the update service's program, when it is registered
QString serviceProgram()
{
    ScHandle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
    if (!scm)
        return {};
    ScHandle svc(OpenServiceW(scm, serviceName(), SERVICE_QUERY_CONFIG));
    if (!svc)
        return {};
    DWORD need = 0;
    QueryServiceConfigW(svc, nullptr, 0, &need);
    QByteArray buf(int(need), Qt::Uninitialized);
    auto *cfg = reinterpret_cast<QUERY_SERVICE_CONFIGW *>(buf.data());
    if (need == 0 || !QueryServiceConfigW(svc, cfg, need, &need))
        return {};
    QString path = QString::fromWCharArray(cfg->lpBinaryPathName).trimmed();
    if (path.startsWith(u'"'))
        path = path.mid(1, path.indexOf(u'"', 1) - 1);
    return QDir::fromNativeSeparators(path);
}
#endif

} // namespace

Updater::Updater(QObject *parent)
    : QObject(parent)
{
    s_updater = this;
    m_automatic = store().value(u"updates/automatic"_s, true).toBool();

    if (kmupdate::publicKey().empty()) {
        m_reason = tr("This build has no key to check updates with; updates come with a new download.");
    } else {
#ifdef Q_OS_WIN
        const QString service = serviceProgram();
        const QString here = QCoreApplication::applicationDirPath();
        if (!service.isEmpty() && QFileInfo(service).absolutePath().compare(here, Qt::CaseInsensitive) == 0)
            m_kind = WindowsService;
        else
            m_reason = tr("This copy was not installed with the installer (portable version): download new versions yourself.");
#else
        const QString appImage = qEnvironmentVariable("APPIMAGE");
        if (appImage.isEmpty() || !QFileInfo(appImage).isFile())
            m_reason = tr("Updates come from your system's packages.");
        else if (!QFileInfo(QFileInfo(appImage).absolutePath()).isWritable() || !QFileInfo(appImage).isWritable())
            m_reason = tr("The AppImage's folder is not writable (%1): it can't update itself there.")
                           .arg(QDir::toNativeSeparators(QFileInfo(appImage).absolutePath()));
        else
            m_kind = AppImage;
#endif
    }
    if (m_kind == None) {
        qCInfo(lcUpdate) << "no self-updates:" << m_reason;
        return;
    }

#ifdef Q_OS_WIN
    // what the service has put in (or a version since passed): gone
    {
        const QRegularExpression re(u"^"_s + QRegularExpression::escape(packageBase())
                                    + u"-(\\d+(?:\\.\\d+){1,3})-windows-x64-setup\\.exe(?:\\.sig|\\.part)?$"_s);
        QDir dir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/updates"_s);
        const QStringList files = dir.entryList(QDir::Files);
        for (const QString &f : files) {
            const auto m = re.match(f);
            if (!m.hasMatch() || !kmupdate::newerVersion(m.captured(1).toStdString(), currentVersion().toStdString()))
                dir.remove(f);
        }
    }
#endif
    m_net = new QNetworkAccessManager(this);
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this] {
        if (m_automatic && m_state != Ready)
            check();
        m_timer->start(kEveryMs);
    });
    m_timer->start(kFirstCheckMs);
    // a downloaded update goes in as the app quits
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        if (m_state == Ready && !m_installed)
            install(m_restart);
    });
}

Updater::~Updater()
{
    if (s_updater == this)
        s_updater = nullptr;
}

Updater *Updater::create(QQmlEngine *, QJSEngine *)
{
    auto *u = s_updater ? s_updater : new Updater(qApp);
    QQmlEngine::setObjectOwnership(u, QQmlEngine::CppOwnership);
    return u;
}

QString Updater::currentVersion() const
{
    return QStringLiteral(KMESSAGING_VERSION);
}

void Updater::setAutomatic(bool on)
{
    if (m_automatic == on)
        return;
    m_automatic = on;
    store().setValue(u"updates/automatic"_s, on);
    Q_EMIT automaticChanged();
}

void Updater::setState(State s, const QString &error)
{
    m_state = s;
    m_error = error;
    if (!error.isEmpty())
        qCWarning(lcUpdate) << error;
    Q_EMIT stateChanged();
}

QString Updater::downloadPath() const
{
    if (m_kind == AppImage) {
        // beside the AppImage: the same file system, so the swap is a rename
        const QFileInfo self(qEnvironmentVariable("APPIMAGE"));
        return self.absolutePath() + u"/."_s + self.fileName() + u".update"_s;
    }
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/updates/"_s + m_assetName;
}

void Updater::check()
{
    if (m_kind == None || m_state == Checking || m_state == Downloading || m_state == Verifying || m_state == Ready)
        return;
    setState(Checking);
    // (KMESSAGING_UPDATE_FEED: another list in GitHub's form, for testing;
    // what it offers still needs the signature)
    QUrl feed(qEnvironmentVariable("KMESSAGING_UPDATE_FEED"));
    if (feed.isEmpty())
        feed = QUrl(u"https://api.github.com/repos/" KMESSAGING_UPDATE_REPO "/releases?per_page=30"_s);
    QNetworkRequest req(feed);
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray("Kmessaging/" KMESSAGING_VERSION));
    req.setTransferTimeout(30000);
    m_reply = m_net->get(req);
    QNetworkReply *reply = m_reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] { onReleases(reply); });
}

void Updater::onReleases(QNetworkReply *reply)
{
    reply->deleteLater();
    m_lastCheck = QDateTime::currentDateTime();
    if (reply->error() != QNetworkReply::NoError) {
        setState(Failed, tr("Could not check for updates: %1").arg(reply->errorString()));
        return;
    }
    const QJsonArray releases = QJsonDocument::fromJson(reply->readAll()).array();
    const QString suffix = m_kind == AppImage ? u"x86_64.AppImage"_s : u"windows-x64-setup.exe"_s;
    const QRegularExpression re(u"^"_s + QRegularExpression::escape(packageBase()) + u"-(\\d+(?:\\.\\d+){1,3})-"_s
                                + QRegularExpression::escape(suffix) + u"$"_s);
    QString bestVersion = currentVersion();
    QJsonObject bestAsset, bestRelease;
    QUrl bestSig;
    for (const auto &rv : releases) {
        const QJsonObject rel = rv.toObject();
        if (rel.value("draft"_L1).toBool() || rel.value("prerelease"_L1).toBool() != kDev)
            continue;
        const QJsonArray assets = rel.value("assets"_L1).toArray();
        for (const auto &av : assets) {
            const QJsonObject asset = av.toObject();
            const QString name = asset.value("name"_L1).toString();
            const auto m = re.match(name);
            if (!m.hasMatch() || !kmupdate::newerVersion(m.captured(1).toStdString(), bestVersion.toStdString()))
                continue;
            // only with its signature beside it
            for (const auto &sv : assets) {
                const QJsonObject sig = sv.toObject();
                if (sig.value("name"_L1).toString() == name + u".sig"_s) {
                    bestVersion = m.captured(1);
                    bestAsset = asset;
                    bestRelease = rel;
                    bestSig = QUrl(sig.value("browser_download_url"_L1).toString());
                }
            }
        }
    }
    if (bestAsset.isEmpty()) {
        qCInfo(lcUpdate) << "up to date:" << currentVersion();
        setState(UpToDate);
        return;
    }
    m_version = bestVersion;
    m_assetName = bestAsset.value("name"_L1).toString();
    m_assetUrl = QUrl(bestAsset.value("browser_download_url"_L1).toString());
    m_assetSize = qint64(bestAsset.value("size"_L1).toDouble());
    m_sigUrl = bestSig;
    m_releaseUrl = bestRelease.value("html_url"_L1).toString();
    qCInfo(lcUpdate) << "found" << m_assetName << m_assetSize << "bytes";
    cleanOld();
    fetchSignature();
}

// what an earlier version left in the download folder (Windows)
void Updater::cleanOld()
{
    if (m_kind != WindowsService)
        return;
    QDir dir(QFileInfo(downloadPath()).absolutePath());
    const QStringList files = dir.entryList(QDir::Files);
    for (const QString &f : files) {
        if (f != m_assetName && f != m_assetName + u".sig"_s)
            dir.remove(f);
    }
}

void Updater::fetchSignature()
{
    setState(Downloading);
    m_progress = 0;
    Q_EMIT progressChanged();
    QNetworkRequest req(m_sigUrl);
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray("Kmessaging/" KMESSAGING_VERSION));
    req.setTransferTimeout(30000);
    m_reply = m_net->get(req);
    QNetworkReply *reply = m_reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const QByteArray sig = reply->read(4096).trimmed();
        if (reply->error() != QNetworkReply::NoError || sig.isEmpty()) {
            setState(Failed, tr("Could not download the update: %1").arg(reply->errorString()));
            return;
        }
        m_signature = sig;
        // already here from before (a check before the last quit)
        const QFileInfo done(downloadPath());
        if (done.exists() && done.size() == m_assetSize) {
            verifyDownloaded();
            return;
        }
        fetchFile();
    });
}

void Updater::fetchFile()
{
    const QString path = downloadPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    delete m_out;
    m_out = new QFile(path + u".part"_s, this);
    if (!m_out->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setState(Failed, tr("Could not save the update: %1").arg(m_out->errorString()));
        return;
    }
    QNetworkRequest req(m_assetUrl);
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray("Kmessaging/" KMESSAGING_VERSION));
    // no data for a minute: given up (a big file may take long, but moves)
    req.setTransferTimeout(60000);
    m_reply = m_net->get(req);
    QNetworkReply *reply = m_reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        if (m_out && m_out->write(reply->readAll()) < 0)
            reply->abort();
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 got, qint64 total) {
        if (total <= 0)
            total = m_assetSize;
        m_progress = total > 0 ? double(got) / double(total) : 0;
        Q_EMIT progressChanged();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, path] {
        reply->deleteLater();
        if (m_out)
            m_out->write(reply->readAll());
        const bool written = m_out && m_out->flush() && m_out->error() == QFileDevice::NoError;
        if (m_out)
            m_out->close();
        if (reply->error() != QNetworkReply::NoError || !written) {
            const QString why = reply->error() != QNetworkReply::NoError ? reply->errorString() : m_out->errorString();
            if (m_out)
                m_out->remove();
            setState(Failed, tr("Could not download the update: %1").arg(why));
            return;
        }
        QFile::remove(path);
        if (!m_out->rename(path)) {
            setState(Failed, tr("Could not save the update: %1").arg(m_out->errorString()));
            return;
        }
        verifyDownloaded();
    });
}

void Updater::verifyDownloaded()
{
    setState(Verifying);
    const QString path = downloadPath();
    const std::string name = m_assetName.toStdString();
    const std::string sig = m_signature.toStdString();
    QPointer<Updater> self(this);
    QThreadPool::globalInstance()->start([self, path, name, sig] {
        const std::string sha = kmupdate::sha256File(QFile::encodeName(path).toStdString());
        const bool ok = !sha.empty() && kmupdate::verify(name, sha, sig);
        QMetaObject::invokeMethod(qApp, [self, ok, path] {
            if (!self)
                return;
            if (!ok) {
                QFile::remove(path);
                self->setState(Failed, tr("The downloaded update has no valid signature; it was deleted."));
                return;
            }
            if (self->m_kind == WindowsService) {
                // the signature beside it, for the service to check again
                QFile sigFile(path + u".sig"_s);
                if (!sigFile.open(QIODevice::WriteOnly | QIODevice::Truncate) || sigFile.write(self->m_signature) < 0) {
                    self->setState(Failed, tr("Could not save the update: %1").arg(sigFile.errorString()));
                    return;
                }
            }
            qCInfo(lcUpdate) << "ready:" << self->m_assetName;
            self->setState(Ready);
        });
    });
}

void Updater::restartAndUpdate()
{
    if (m_state != Ready)
        return;
    m_restart = true;
    QCoreApplication::quit();
}

bool Updater::install(bool restart)
{
    m_installed = true;
    const QString path = downloadPath();
#ifdef Q_OS_WIN
    ScHandle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
    ScHandle svc(scm ? OpenServiceW(scm, serviceName(), SERVICE_START) : nullptr);
    if (!svc) {
        qCWarning(lcUpdate) << "update service not reachable:" << GetLastError();
        return false;
    }
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    const std::wstring setup = QDir::toNativeSeparators(path).toStdWString();
    const std::wstring sig = QDir::toNativeSeparators(path + u".sig"_s).toStdWString();
    const std::wstring who = restart ? std::to_wstring(session) : std::wstring(L"-");
    const wchar_t *args[] = {L"install", setup.c_str(), sig.c_str(), who.c_str()};
    if (!StartServiceW(svc, 4, args)) {
        qCWarning(lcUpdate) << "could not start the update service:" << GetLastError();
        return false;
    }
    qCInfo(lcUpdate) << "update service started for" << m_assetName;
    return true;
#else
    const QString target = qEnvironmentVariable("APPIMAGE");
    QFile f(path);
    f.setPermissions(QFileInfo(target).permissions() | QFileDevice::ExeOwner | QFileDevice::ReadOwner
                     | QFileDevice::ExeGroup | QFileDevice::ReadGroup | QFileDevice::ExeOther
                     | QFileDevice::ReadOther);
    // a rename over it: the running AppImage keeps the old file open
    if (std::rename(QFile::encodeName(path).constData(), QFile::encodeName(target).constData()) != 0) {
        qCWarning(lcUpdate) << "could not replace" << target << ":" << qt_error_string();
        return false;
    }
    qCInfo(lcUpdate) << target << "is now" << m_version;
    if (restart) {
        // the new one once this one is gone (one instance at a time)
        // (without what this AppImage's start set up: it points into its
        // mount, gone with it)
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        const QString mount = qEnvironmentVariable("APPDIR");
        for (const QString &key : env.keys()) {
            if (key == "APPDIR"_L1 || key == "APPIMAGE"_L1 || key == "ARGV0"_L1 || key == "OWD"_L1
                || (!mount.isEmpty() && env.value(key).contains(mount)))
                env.remove(key);
        }
        QProcess p;
        p.setProgram(u"/bin/sh"_s);
        p.setArguments({u"-c"_s, u"while kill -0 \"$1\" 2>/dev/null; do sleep 0.2; done; exec \"$2\""_s, u"sh"_s,
                        QString::number(QCoreApplication::applicationPid()), target});
        p.setProcessEnvironment(env);
        p.setWorkingDirectory(QDir::homePath());
        p.startDetached();
    }
    return true;
#endif
}
