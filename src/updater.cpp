#include "updater.h"

#include "accountdirs.h"

#include "autostart.h"
#include "update/folderupdate.h"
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
#include <QThread>
#include <QThreadPool>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <csignal>
#include <cstdio>
#include <unistd.h>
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

// the other flavour (the stable app's for the dev one, and back): what an
// update between them installs and what it takes over
struct Flavour
{
    QLatin1StringView base;    // the release files' name
    QLatin1StringView exe;
    QLatin1StringView display; // the Windows autostart entry's name
};
constexpr Flavour kStable{"Kmessaging"_L1, "kmessaging"_L1, "Kmessaging"_L1};
constexpr Flavour kDevFlavour{"Kmessaging-dev"_L1, "kmessaging-dev"_L1, "Kmessaging dev"_L1};
constexpr Flavour kOther = kDev ? kStable : kDevFlavour;

// in the data folder both flavours share: "moved-from-<exe>", left by the
// app that went over to the other one (Updater::takeOverFromOther)
QString movedMarker(QLatin1StringView fromExe)
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/moved-from-"_s + fromExe;
}

constexpr int kFirstCheckMs = 60 * 1000;
constexpr int kEveryMs = 6 * 60 * 60 * 1000;

QSettings store()
{
    return QSettings(QStringLiteral("kmessaging"), QStringLiteral("settings"));
}

#ifndef Q_OS_WIN
// the package manager this very program came from: it is where the package
// puts it, with the helper beside, and the manager knows the package
bool fromDeb()
{
    return QFile::exists(u"/var/lib/dpkg/info/" KMESSAGING_EXE ".list"_s) && QFile::exists(u"/usr/bin/apt-get"_s);
}

bool fromPacman()
{
    return QFile::exists(u"/usr/bin/pacman"_s)
        && !QDir(u"/var/lib/pacman/local"_s)
                .entryList({u"" KMESSAGING_EXE "-" KMESSAGING_VERSION "-*"_s}, QDir::Dirs | QDir::NoDotAndDotDot).isEmpty();
}

QString packageHelper()
{
    return QStringLiteral(KMESSAGING_PACKAGE_UPDATE);
}
#endif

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
    // (the dev app follows the development versions unless told not to,
    // the stable one only when told to; both read the one setting)
    m_devChannel = store().value(u"updates/devChannel"_s, kDev).toBool();

    if (kmupdate::publicKey().empty()) {
        m_reason = tr("This build has no key to check updates with; updates come with a new download.");
    } else {
#ifdef Q_OS_WIN
        const QString service = serviceProgram();
        const QString here = QCoreApplication::applicationDirPath();
        if (!service.isEmpty() && QFileInfo(service).absolutePath().compare(here, Qt::CaseInsensitive) == 0)
            m_kind = WindowsService;
        // (an installed one whose service is gone is not the portable one)
        else if (QFile::exists(here + u"/uninstall.exe"_s) || !QFile::exists(here + u"/" KMESSAGING_BRIDGED ".exe"_s))
            m_reason = tr("The update service is missing: install the new version with its installer.");
        else if (!folderupdate::writable(here))
            m_reason = tr("The app's folder is not writable (%1): it can't update itself there.").arg(QDir::toNativeSeparators(here));
        else
            m_kind = Portable;
#else
        const QString appImage = qEnvironmentVariable("APPIMAGE");
        if (appImage.isEmpty() || !QFileInfo(appImage).isFile()) {
            const bool ours = QCoreApplication::applicationFilePath() == u"/usr/bin/" KMESSAGING_EXE ""_s
                && !packageHelper().isEmpty() && QFileInfo(packageHelper()).isExecutable()
                && !QStandardPaths::findExecutable(u"pkexec"_s).isEmpty();
            if (ours && fromDeb())
                m_kind = Deb;
            else if (ours && fromPacman())
                m_kind = Pacman;
            else
                m_reason = tr("Updates come from your system's packages.");
        }
        // (replaced by a rename: that takes the folder. A file of the user's
        // own may be read-only: until 0.8.1 one that came with a change of
        // flavour was)
        else if (!QFileInfo(QFileInfo(appImage).absolutePath()).isWritable()
                 || (!QFileInfo(appImage).isWritable() && QFileInfo(appImage).ownerId() != uint(getuid())))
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

    // a package already put in, or a version since passed: gone
    if (asksPassword()) {
        const QRegularExpression re(u"^" KMESSAGING_EXE "[_-](\\d+(?:\\.\\d+){1,3})[_-].*(?:deb|zst)(?:\\.sig|\\.part)?$"_s);
        QDir dir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/updates"_s);
        const QStringList files = dir.entryList(QDir::Files);
        for (const QString &f : files) {
            const auto m = re.match(f);
            if (!m.hasMatch() || !kmupdate::newerVersion(m.captured(1).toStdString(), currentVersion().toStdString()))
                dir.remove(f);
        }
    }
    // the files the last update replaced
    if (m_kind == Portable)
        folderupdate::clean(QCoreApplication::applicationDirPath());
#ifdef Q_OS_WIN
    // what the service has put in (or a version since passed): gone
    {
        const QRegularExpression re(u"^(?:Kmessaging|Kmessaging-dev)"_s
                                    + u"-(\\d+(?:\\.\\d+){1,3})-windows-x64(?:-setup\\.exe|\\.zip)(?:\\.sig|\\.part)?$"_s);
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
        // (a package not: that takes a password)
        if (m_state == Ready && !m_installed && !asksPassword())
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

bool Updater::dev() const
{
    return kDev;
}

void Updater::setDevChannel(bool on)
{
    if (m_devChannel == on)
        return;
    m_devChannel = on;
    store().setValue(u"updates/devChannel"_s, on);
    Q_EMIT devChannelChanged();
    // what there is to have changes with it: looked at again
    if (m_kind != None && (m_state == Idle || m_state == UpToDate || m_state == Failed))
        check();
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
    if (m_kind == None || m_state == Checking || m_state == Downloading || m_state == Verifying || m_state == Ready
        || m_state == Installing)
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
    // what follows the version in the file's name
    const QString suffix = m_kind == AppImage ? u"-x86_64\\.AppImage"_s
        : m_kind == Deb                       ? u"_amd64\\.deb"_s
        : m_kind == Pacman                    ? u"-\\d+-x86_64\\.pkg\\.tar\\.zst"_s
        : m_kind == Portable                  ? u"-windows-x64\\.zip"_s
                                              : u"-windows-x64-setup\\.exe"_s;
    // the stable releases always; the development ones (pre-releases, the
    // dev app's files) when chosen. The newest wins, at the same version the
    // stable one; one of the other flavour moves this app over to it.
    struct Channel
    {
        QString base;
        bool prerelease;
        bool stable;
    };
    QList<Channel> channels{{QString(kStable.base), false, true}};
    if (m_devChannel)
        channels.append({QString(kDevFlavour.base), true, false});
    // the packages are named for the program, and keep to their flavour
    if (asksPassword())
        channels = {{QStringLiteral(KMESSAGING_EXE), kDev, !kDev}};
    QString bestVersion = currentVersion();
    QJsonObject bestAsset, bestRelease;
    QUrl bestSig;
    bool bestStable = false;
    bool found = false;
    for (const Channel &ch : std::as_const(channels)) {
        const QRegularExpression re(u"^"_s + QRegularExpression::escape(ch.base) + (m_kind == Deb ? u"_"_s : u"-"_s)
                                    + u"(\\d+(?:\\.\\d+){1,3})"_s + suffix + u"$"_s);
        for (const auto &rv : releases) {
            const QJsonObject rel = rv.toObject();
            if (rel.value("draft"_L1).toBool() || rel.value("prerelease"_L1).toBool() != ch.prerelease)
                continue;
            const QJsonArray assets = rel.value("assets"_L1).toArray();
            for (const auto &av : assets) {
                const QJsonObject asset = av.toObject();
                const QString name = asset.value("name"_L1).toString();
                const auto m = re.match(name);
                if (!m.hasMatch())
                    continue;
                const std::string v = m.captured(1).toStdString();
                // newer than what is best so far; at the same version the
                // stable one wins (the dev app goes over to it)
                const bool better = kmupdate::newerVersion(v, bestVersion.toStdString())
                    || (found && ch.stable && !bestStable && !kmupdate::newerVersion(bestVersion.toStdString(), v));
                if (!better)
                    continue;
                // only with its signature beside it (.sig; not for pacman,
                // which takes a .sig for a PGP one and refuses the package)
                const QString sigName = name + (m_kind == Pacman ? u".ed25519"_s : u".sig"_s);
                for (const auto &sv : assets) {
                    const QJsonObject sig = sv.toObject();
                    if (sig.value("name"_L1).toString() == sigName) {
                        bestVersion = m.captured(1);
                        bestAsset = asset;
                        bestRelease = rel;
                        bestSig = QUrl(sig.value("browser_download_url"_L1).toString());
                        bestStable = ch.stable;
                        found = true;
                    }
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
    m_availableDev = !bestStable;
    m_switching = bestStable == kDev;
    m_assetName = bestAsset.value("name"_L1).toString();
    m_assetUrl = QUrl(bestAsset.value("browser_download_url"_L1).toString());
    m_assetSize = qint64(bestAsset.value("size"_L1).toDouble());
    m_sigUrl = bestSig;
    m_releaseUrl = bestRelease.value("html_url"_L1).toString();
    qCInfo(lcUpdate) << "found" << m_assetName << m_assetSize << "bytes";
    cleanOld();
    fetchSignature();
}

// what an earlier version left in the download folder
void Updater::cleanOld()
{
    if (m_kind == AppImage)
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
    if (asksPassword()) // nobody else looks in or puts anything there
        QFile::setPermissions(QFileInfo(path).absolutePath(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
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
    const QString folder = m_kind == Portable ? QCoreApplication::applicationDirPath() : QString();
    QThreadPool::globalInstance()->start([self, path, name, sig, folder] {
        const std::string sha = kmupdate::sha256File(QFile::encodeName(path).toStdString());
        const bool ok = !sha.empty() && kmupdate::verify(name, sha, sig);
        // unpacked now, so that quitting takes no time
        QString trouble;
        const bool unpacked = !ok || folder.isEmpty() || folderupdate::unpack(path, folder, &trouble);
        QMetaObject::invokeMethod(qApp, [self, ok, path, unpacked, trouble] {
            if (!self)
                return;
            if (!ok) {
                QFile::remove(path);
                self->setState(Failed, tr("The downloaded update has no valid signature; it was deleted."));
                return;
            }
            if (!unpacked) {
                self->setState(Failed, tr("Could not unpack the update: %1").arg(trouble));
                return;
            }
            if (self->m_kind != AppImage && self->m_kind != Portable) {
                // the signature beside it, for the service or the helper to
                // check again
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
    if (asksPassword()) {
        installPackage();
        return;
    }
    m_restart = true;
    QCoreApplication::quit();
}

// the password asked, the package put in, then all of it started again
void Updater::installPackage()
{
#ifndef Q_OS_WIN
    setState(Installing);
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
    const auto done = [this, p](int code, const QString &trouble) {
        if (m_state != Installing)
            return;
        const QString said = QString::fromLocal8Bit(p->readAll()).trimmed();
        p->deleteLater();
        if (code == 0) {
            qCInfo(lcUpdate) << m_version << "installed";
            m_installed = true;
            QFile::remove(downloadPath());
            QFile::remove(downloadPath() + u".sig"_s);
            restartBridged();
            startAfterExit(u"/usr/bin/" KMESSAGING_EXE ""_s);
            QCoreApplication::quit();
            return;
        }
        qCWarning(lcUpdate) << "package-update:" << code << said;
        // 126: the question closed; 127: refused, or nothing to ask with
        if (code == 126) {
            setState(Ready);
            return;
        }
        const QString why = !trouble.isEmpty() ? tr("The system could not install the update: %1").arg(trouble)
            : code == 127            ? tr("The administrator's password was not accepted, or the system could not ask for it.")
            : code == 3              ? tr("The downloaded update has no valid signature; it was deleted.")
                                     : tr("The system could not install the update: %1").arg(said.section(u'\n', -3).simplified());
        if (code == 3)
            QFile::remove(downloadPath());
        setState(Failed, why);
    };
    connect(p, &QProcess::finished, this, [done](int code, QProcess::ExitStatus how) {
        done(how == QProcess::NormalExit ? code : 1, {});
    });
    connect(p, &QProcess::errorOccurred, this, [done, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            done(1, p->errorString());
    });
    p->start(u"pkexec"_s, {packageHelper(), downloadPath()});
#endif
}

bool Updater::install(bool restart)
{
    m_installed = true;
    const QString path = downloadPath();
    // over to the other flavour: it takes the accounts on from what is left here
    if (m_switching) {
        const QString marker = movedMarker(QLatin1StringView(KMESSAGING_EXE));
        QDir().mkpath(QFileInfo(marker).absolutePath());
        QFile f(marker);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write(QByteArray(KMESSAGING_VERSION "\n"));
    }
#ifdef Q_OS_WIN
    if (m_kind == Portable) {
        const QString here = QCoreApplication::applicationDirPath();
        // over to the other flavour: its programs have other names
        QStringList gone;
        if (m_switching)
            gone = {u"" KMESSAGING_EXE ".exe"_s, u"" KMESSAGING_BRIDGED ".exe"_s, u"" KMESSAGING_EXE "-weblogin.exe"_s};
        QString trouble;
        const bool done = folderupdate::apply(here, gone, &trouble);
        if (done) {
            qCInfo(lcUpdate) << here << "is now" << m_version;
            QFile::remove(path);
            // the old one still runs; the new app starts the new one
            restartBridged();
        } else {
            qCWarning(lcUpdate) << "could not replace" << trouble << "- the old version stays";
            if (m_switching)
                QFile::remove(movedMarker(QLatin1StringView(KMESSAGING_EXE)));
        }
        if (restart)
            startAfterExit(here + u"/"_s + (done && m_switching ? QString(kOther.exe) : QStringLiteral(KMESSAGING_EXE)) + u".exe"_s);
        return done;
    }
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
    const QString self = qEnvironmentVariable("APPIMAGE");
    QString target = self;
    // over to the other flavour: under its file's name when this one has
    // this flavour's (else, renamed by the user, the name stays)
    static const QRegularExpression ownName(u"^"_s + QRegularExpression::escape(packageBase())
                                            + u"-\\d+(?:\\.\\d+){1,3}-x86_64\\.AppImage$"_s);
    if (m_switching && ownName.match(QFileInfo(self).fileName()).hasMatch())
        target = QFileInfo(self).absolutePath() + u"/"_s + m_assetName;
    // the rights of the file running now, and those it can't do without: to
    // be started, and written over by the next update. Without them the old
    // file stays.
    constexpr auto needed = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
    const auto failed = [&](const char *what, const QString &why) {
        qCWarning(lcUpdate) << what << target << ":" << why;
        // (this app stays: its accounts are not to be taken over)
        if (m_switching)
            QFile::remove(movedMarker(QLatin1StringView(KMESSAGING_EXE)));
        if (restart)
            startAfterExit(self);
        return false;
    };
    QFile f(path);
    if (!f.setPermissions(QFileInfo(self).permissions() | needed | QFileDevice::ExeGroup | QFileDevice::ReadGroup
                          | QFileDevice::ExeOther | QFileDevice::ReadOther))
        return failed("could not make the new file executable, kept", f.errorString());
    if (!QFileInfo(path).isExecutable())
        return failed("the new file can't be executed here, kept", path);
    // a rename over it: the running AppImage keeps the old file open
    if (std::rename(QFile::encodeName(path).constData(), QFile::encodeName(target).constData()) != 0)
        return failed("could not replace", qt_error_string());
    if (target != self)
        QFile::remove(self);
    qCInfo(lcUpdate) << target << "is now" << m_version;
    if (restart)
        startAfterExit(target);
    return true;
#endif
}

// ---------------------------------------------------------------------------
// the accounts of the bridge daemon (WhatsApp, Messenger, Instagram) between
// the two flavours: taken over after an update moved the app over, or
// imported by hand (Settings > Updates: the Arch and .deb packages of the two
// install side by side, with no update between them)

namespace {

QString otherBridged()
{
    return QString(kOther.exe) + u"-bridged"_s;
}

QString bridgedDir(const QString &name)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/"_s + name;
}

// a daemon's folder with an account in it: a network's database
bool hasAccounts(const QString &dir)
{
    const QStringList nets = QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &n : nets) {
        if (QFileInfo::exists(dir + u"/"_s + n + u"/bridge.db"_s) || QFileInfo::exists(dir + u"/"_s + n + u"/store.db"_s))
            return true;
    }
    return false;
}

// "import-from-<exe>": asked in the settings, done at the next start, before
// the daemon is started
QString importMarker(QLatin1StringView fromExe)
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/import-from-"_s + fromExe;
}

// a bridge daemon stopped (this flavour's too: it may still run from before,
// holding its database)
void stopBridged(const QString &name)
{
#ifdef Q_OS_WIN
    QProcess p;
    p.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
    p.start(u"taskkill.exe"_s, {u"/F"_s, u"/IM"_s, name + u".exe"_s});
    p.waitForFinished(10000);
#else
    // (a systemd user service, as the .deb/Arch packages install it)
    if (!QStandardPaths::findExecutable(u"systemctl"_s).isEmpty())
        QProcess::execute(u"systemctl"_s, {u"--user"_s, u"stop"_s, name + u".service"_s});
    // started by the AppImage, or by hand: found by its name, this user's only
    QList<pid_t> pids;
    const QStringList procs = QDir(u"/proc"_s).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &d : procs) {
        bool ok = false;
        const pid_t pid = pid_t(d.toInt(&ok));
        if (!ok || pid == pid_t(QCoreApplication::applicationPid()))
            continue;
        QFile cmd(u"/proc/"_s + d + u"/cmdline"_s);
        if (!cmd.open(QIODevice::ReadOnly) || QFileInfo(cmd).ownerId() != uint(getuid()))
            continue;
        const QByteArray argv0 = cmd.read(4096).split('\0').value(0);
        if (QFileInfo(QString::fromLocal8Bit(argv0)).fileName() == name)
            pids.append(pid);
    }
    for (pid_t pid : std::as_const(pids))
        ::kill(pid, SIGTERM);
    for (int i = 0; i < 50 && !pids.isEmpty(); ++i) {
        QThread::msleep(100);
        pids.removeIf([](pid_t pid) { return ::kill(pid, 0) != 0; });
    }
    for (pid_t pid : std::as_const(pids))
        ::kill(pid, SIGKILL);
#endif
}

// this flavour's daemon, still the old program after an update: the user
// service again, or, started by the app itself, stopped (the app starts it)
void restartBridgedNow()
{
#ifdef Q_OS_WIN
    stopBridged(QStringLiteral(KMESSAGING_BRIDGED));
#else
    const QString unit = QStringLiteral(KMESSAGING_BRIDGED ".service");
    const bool systemd = !QStandardPaths::findExecutable(u"systemctl"_s).isEmpty();
    if (systemd) {
        QProcess::execute(u"systemctl"_s, {u"--user"_s, u"daemon-reload"_s});
        if (QProcess::execute(u"systemctl"_s, {u"--user"_s, u"--quiet"_s, u"is-active"_s, unit}) == 0
            && QProcess::execute(u"systemctl"_s, {u"--user"_s, u"restart"_s, unit}) == 0) {
            qCInfo(lcUpdate) << unit << "restarted";
            return;
        }
    }
    stopBridged(QStringLiteral(KMESSAGING_BRIDGED));
#endif
}

// the other flavour's accounts become this one's; what this one had is kept
// aside (<folder>.before-<date>), not deleted
bool moveAccounts()
{
    accountdirs::moveAll(!kDev, QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss"_s));
    stopBridged(otherBridged());
    stopBridged(QStringLiteral(KMESSAGING_BRIDGED));
    const QString from = bridgedDir(otherBridged());
    const QString to = bridgedDir(QStringLiteral(KMESSAGING_BRIDGED));
    if (!QFileInfo::exists(from))
        return false;
    if (QFileInfo::exists(to)) {
        const QString aside = to + u".before-"_s + QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss"_s);
        if (!QDir().rename(to, aside)) {
            qCWarning(lcUpdate) << "could not move" << to << "aside";
            return false;
        }
        qCInfo(lcUpdate) << "kept" << to << "as" << aside;
    }
    if (!QDir().rename(from, to)) {
        qCWarning(lcUpdate) << "could not move" << from << "to" << to;
        return false;
    }
    qCInfo(lcUpdate) << "moved" << from << "to" << to;
    return true;
}

} // namespace

void Updater::restartBridged()
{
    restartBridgedNow();
}

void Updater::takeOverFromOther()
{
    // asked by hand in the settings: the accounts only
    const QString import = importMarker(kOther.exe);
    if (QFile::exists(import)) {
        qCInfo(lcUpdate) << "importing the accounts of" << kOther.exe;
        moveAccounts();
        QFile::remove(import);
    }

    const QString marker = movedMarker(kOther.exe);
    if (!QFile::exists(marker))
        return;
    qCInfo(lcUpdate) << "taking over from" << kOther.exe;
    // the other one's accounts become this one's (the settings are shared
    // already; before 0.7.0 Telegram and Session were too)
    moveAccounts();

    // starting with the desktop: now this app
#ifdef Q_OS_WIN
    QSettings run(u"HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"_s, QSettings::NativeFormat);
    if (run.contains(QString(kOther.display))) {
        run.remove(QString(kOther.display));
        run.sync();
        Autostart::setEnabled(true);
    }
#else
    const QString otherEntry = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + u"/autostart/io.github.damiankantorski."_s + kOther.exe + u".desktop"_s;
    if (QFile::exists(otherEntry)) {
        QFile::remove(otherEntry);
        Autostart::setEnabled(true);
    }
#endif
    QFile::remove(marker);
}

QString Updater::otherName() const
{
    return QString(kOther.display);
}

bool Updater::otherHasAccounts() const
{
    return hasAccounts(bridgedDir(otherBridged())) || accountdirs::any(!kDev);
}

bool Updater::hasOwnAccounts() const
{
    return hasAccounts(bridgedDir(QStringLiteral(KMESSAGING_BRIDGED))) || accountdirs::any(kDev);
}

void Updater::importOtherAccounts()
{
    if (!otherHasAccounts())
        return;
    const QString marker = importMarker(kOther.exe);
    QDir().mkpath(QFileInfo(marker).absolutePath());
    QFile f(marker);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qCWarning(lcUpdate) << "could not write" << marker << f.errorString();
        return;
    }
    f.write(QByteArray(KMESSAGING_VERSION "\n"));
    f.close();
    // done at the next start, before this flavour's daemon is started
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    startAfterExit(appImage.isEmpty() ? QCoreApplication::applicationFilePath() : appImage);
    QCoreApplication::quit();
}

void Updater::startAfterExit(const QString &program)
{
    // (the new one waits for this one to be gone, --after: one instance at a
    // time; without what an AppImage's start set up, which points into its
    // mount, gone with it)
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString mount = qEnvironmentVariable("APPDIR");
    if (!mount.isEmpty()) {
        for (const QString &key : env.keys()) {
            if (key == "APPDIR"_L1 || key == "APPIMAGE"_L1 || key == "ARGV0"_L1 || key == "OWD"_L1
                || env.value(key).contains(mount))
                env.remove(key);
        }
    }
    QProcess p;
    p.setProgram(program);
    p.setArguments({u"--after"_s, QString::number(QCoreApplication::applicationPid())});
    p.setProcessEnvironment(env);
    p.setWorkingDirectory(QDir::homePath());
    if (!p.startDetached())
        qCWarning(lcUpdate) << "could not start" << program << "again";
}
