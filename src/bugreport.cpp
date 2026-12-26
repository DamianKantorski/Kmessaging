#include "bugreport.h"

#include "applog.h"
#include "report/redact.h"
#include "report/seal.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QLocale>
#include <QQuickWindow>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QStyleHints>
#include <QSysInfo>
#include <QThread>
#include <QUrl>
#include <QUrlQuery>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace Qt::StringLiterals;

namespace
{
constexpr auto kCertificate = ":/report/report-cert.pem"_L1;

QString installKind()
{
#ifdef Q_OS_WIN
    const QDir here(QCoreApplication::applicationDirPath());
    return here.exists(u"uninstall.exe"_s) ? u"installer"_s : u"portable"_s;
#else
    if (qEnvironmentVariableIsSet("APPIMAGE"))
        return u"AppImage"_s;
    if (QFile::exists(u"/.flatpak-info"_s))
        return u"Flatpak"_s;
    if (QFile::exists(u"/var/lib/dpkg/info/" KMESSAGING_EXE ".list"_s))
        return u"deb"_s;
    if (!QDir(u"/var/lib/pacman/local"_s).entryList({u"" KMESSAGING_EXE "-" KMESSAGING_VERSION "-*"_s}, QDir::Dirs).isEmpty())
        return u"Arch package"_s;
    return u"own build"_s;
#endif
}

QString memory()
{
#ifdef Q_OS_WIN
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    if (GlobalMemoryStatusEx(&m))
        return u"%1 MB, %2 MB free"_s.arg(m.ullTotalPhys >> 20).arg(m.ullAvailPhys >> 20);
#else
    QFile f(u"/proc/meminfo"_s);
    if (f.open(QIODevice::ReadOnly)) {
        qint64 total = 0, free = 0;
        for (const QByteArray &l : f.readAll().split('\n')) {
            const auto kb = [&l] { return l.simplified().split(' ').value(1).toLongLong(); };
            if (l.startsWith("MemTotal:"))
                total = kb();
            else if (l.startsWith("MemAvailable:"))
                free = kb();
        }
        return u"%1 MB, %2 MB free"_s.arg(total / 1024).arg(free / 1024);
    }
#endif
    return u"?"_s;
}

QString graphics()
{
    switch (QQuickWindow::graphicsApi()) {
    case QSGRendererInterface::Software: return u"software"_s;
    case QSGRendererInterface::OpenGL: return u"OpenGL"_s;
    case QSGRendererInterface::Direct3D11: return u"Direct3D 11"_s;
    case QSGRendererInterface::Direct3D12: return u"Direct3D 12"_s;
    case QSGRendererInterface::Vulkan: return u"Vulkan"_s;
    default: return u"?"_s;
    }
}
}

QString BugReport::system()
{
    QStringList out;
    const auto add = [&out](const char *what, const QString &value) { out << QLatin1StringView(what) + u": "_s + value; };
    add("App", u"" KMESSAGING_DISPLAY " " KMESSAGING_VERSION " ("_s + installKind() + u')');
    add("System", QSysInfo::prettyProductName());
    add("Kernel", QSysInfo::kernelType() + u' ' + QSysInfo::kernelVersion());
    add("Processor", QSysInfo::currentCpuArchitecture() + u", %1 threads"_s.arg(QThread::idealThreadCount()));
    add("Memory", memory());
    const QStorageInfo disk(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    add("Disk", u"%1 MB free, "_s.arg(disk.bytesAvailable() >> 20) + QString::fromLatin1(disk.fileSystemType()));
    add("Qt", QString::fromLatin1(qVersion()) + u" (built with " QT_VERSION_STR ")"_s);
    add("Window system", QGuiApplication::platformName() + u", "_s + graphics());
    if (const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP"); !desktop.isEmpty())
        add("Desktop", desktop);
    for (const QScreen *s : QGuiApplication::screens())
        add("Screen", u"%1x%2, scale %3, %4 Hz"_s.arg(s->size().width()).arg(s->size().height()).arg(s->devicePixelRatio()).arg(qRound(s->refreshRate())));
    add("Colours", QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark ? u"dark"_s : u"light"_s);
    add("Language", QLocale().name());
    return out.join(u'\n');
}

bool BugReport::canSeal() const
{
    return QFile::exists(kCertificate);
}

void BugReport::collect(bool withLogs)
{
    m_text = u"== System ==\n"_s + system() + u'\n';
    if (withLogs) {
        const QString daemon = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
            + u"/" KMESSAGING_BRIDGED "/daemon.log"_s;
        const Redactor redactor; // one for all: a person keeps their made-up name
        for (const QString &path : applog::files() + QStringList{daemon + u".1"_s, daemon}) {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly))
                continue;
            m_text += u"\n== "_s + QFileInfo(path).fileName() + u" ==\n"_s
                + redactor.text(QString::fromUtf8(f.readAll()).remove(u'\r'));
        }
    }
    Q_EMIT textChanged();
}

QString BugReport::whole(const QString &description) const
{
    return u"== Description ==\n"_s + description.trimmed() + u"\n\n"_s + m_text;
}

bool BugReport::write(const QString &path, const QByteArray &data)
{
    m_error.clear();
    m_file.clear();
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit())
        m_file = path;
    else
        m_error = f.errorString();
    Q_EMIT fileChanged();
    return !m_file.isEmpty();
}

bool BugReport::makeFile(const QString &description)
{
    QFile certificate(kCertificate);
    QString why = u"no certificate"_s;
    QByteArray data;
    if (certificate.open(QIODevice::ReadOnly))
        data = seal(qCompress(whole(description).toUtf8(), 9), certificate.readAll(), &why);
    if (data.isEmpty()) {
        m_file.clear();
        m_error = why;
        Q_EMIT fileChanged();
        return false;
    }
    QString folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (!QDir().mkpath(folder))
        folder = QDir::homePath();
    // (.txt: a kind GitHub takes; the content is text, base64)
    return write(folder + u"/kmessaging-report-"_s + QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss"_s) + u".txt"_s, data);
}

bool BugReport::saveReadable(const QString &description, const QUrl &target)
{
    return write(target.toLocalFile(), whole(description).toUtf8());
}

void BugReport::openIssue(const QString &description) const
{
    // (an address has a limit, about 8 kB at GitHub; the file has it all)
    const QString body = description.trimmed().left(1200)
        + u"\n\n---\n" KMESSAGING_DISPLAY " " KMESSAGING_VERSION " ("_s + installKind() + u"), "_s + QSysInfo::prettyProductName()
        + u"\n\n"_s + tr("Drag the report file here: %1").arg(QFileInfo(m_file).fileName()) + u'\n';
    QUrl url(u"https://github.com/DamianKantorski/Kmessaging/issues/new"_s);
    // everything encoded: '+' and '&' in what was written stay themselves
    url.setQuery(u"body="_s + QString::fromLatin1(QUrl::toPercentEncoding(body)), QUrl::StrictMode);
    QDesktopServices::openUrl(url);
}
