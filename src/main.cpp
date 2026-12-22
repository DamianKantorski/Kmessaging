#include <QApplication>
#include <QPalette>
#include <QStyleHints>
#include <QCommandLineParser>
#include <QIcon>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QLibraryInfo>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTranslator>

#include <clocale>
#include <memory>

#if defined(__GLIBC__)
#include <malloc.h>
#endif
#include <QTimer>

#ifdef Q_OS_WIN
#include <BreezeIcons>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include "singleinstance.h"
#include "wintextscale.h"
#include "crashlog.h"
#ifdef KMESSAGING_WINDOWS_STATIC
// the one .exe: Sonnet's Windows spell checker, linked in as a plugin
#include <QtPlugin>
#include <QtQml/qqmlextensionplugin.h>
Q_IMPORT_PLUGIN(ISpellCheckerClient)
// and the QML modules of qqc2-desktop-style, Sonnet and Prison (Qt's and
// Kirigami's import themselves)
Q_IMPORT_QML_PLUGIN(org_kde_desktopPlugin)
Q_IMPORT_QML_PLUGIN(org_kde_desktop_privatePlugin)
Q_IMPORT_QML_PLUGIN(org_kde_qqc2desktopstyle_privatePlugin)
Q_IMPORT_QML_PLUGIN(org_kde_sonnetPlugin)
Q_IMPORT_QML_PLUGIN(org_kde_prisonPlugin)
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <KDBusService>
#include <cerrno>
#include <csignal>
#include <unistd.h>
#endif
#include <QThread>

#include "desktop.h"
#include "settings.h"
#include "telegram/telegram.h"
#include "bridge/bridge.h"
#include "session/session.h"
#include "storage.h"
#include "updater.h"
#include "autostart.h"
#include "thumbnails.h"

#ifdef Q_OS_WIN
namespace {
// a window program has no console: with KMESSAGING_LOG set, Qt's messages go
// to that file (or %TEMP%\kmessaging.log when it is just 1)
QFile *s_log = nullptr;
void logToFile(QtMsgType, const QMessageLogContext &, const QString &msg)
{
    static QMutex lock;
    QMutexLocker l(&lock);
    s_log->write(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz ")).toUtf8() + msg.toUtf8() + "\r\n");
    s_log->flush();
}
void startLog()
{
    QString path = qEnvironmentVariable("KMESSAGING_LOG");
    if (path.isEmpty()) {
        // a crash says why even without the log
        installCrashLog(QDir::tempPath() + QStringLiteral("/kmessaging-crash.log"));
        return;
    }
    if (path == QStringLiteral("1"))
        path = QDir::tempPath() + QStringLiteral("/kmessaging.log");
    installCrashLog(path);
    // with the log on, Session's own (libsession's) messages too
    if (!qEnvironmentVariableIsSet("QT_LOGGING_RULES"))
        qputenv("QT_LOGGING_RULES", "kmessaging.session*.debug=true");
    s_log = new QFile(path);
    if (s_log->open(QIODevice::WriteOnly | QIODevice::Truncate))
        qInstallMessageHandler(logToFile);
}
}
#endif

int main(int argc, char *argv[])
{
#if defined(__GLIBC__)
    // glibc gives each thread that allocates an arena of its own, up to 8 per
    // core; TDLib, the image loaders and the render thread made 15 of them,
    // each keeping its own free pages. A few shared ones hold far less.
    // Before any thread starts.
    mallopt(M_ARENA_MAX, 4);
#endif
    // WhatsApp clips are short and small; decoding them on the CPU is cheap,
    // while hardware decoding (NVDEC/CUDA on NVIDIA) pulls a whole GPU compute
    // stack into the process and can run out of decode surfaces. Set the
    // variable yourself (e.g. "cuda,vaapi") to bring it back.
    if (!qEnvironmentVariableIsSet("QT_FFMPEG_DECODING_HW_DEVICE_TYPES"))
        qputenv("QT_FFMPEG_DECODING_HW_DEVICE_TYPES", "");
    // we never encode; don't let the encoder side probe the GPU either
    if (!qEnvironmentVariableIsSet("QT_FFMPEG_ENCODING_HW_DEVICE_TYPES"))
        qputenv("QT_FFMPEG_ENCODING_HW_DEVICE_TYPES", "");

#ifdef Q_OS_WIN
    startLog();
#endif
    // Kirigami's desktop style needs QApplication (QStyle)
    QApplication app(argc, argv);
    // Qt has just taken the system's locale; FFmpeg reads numbers with
    // strtod(), and where the comma is the decimal separator it takes the one
    // in "min(1920,iw)" for part of the number. What the user sees goes
    // through QLocale, which this does not touch.
    std::setlocale(LC_NUMERIC, "C");
    // domain + name make the D-Bus name KDBusService registers: exactly the
    // app id (io.github.damiankantorski.kmessaging), the one name a Flatpak
    // sandbox lets an app own unasked
    QApplication::setApplicationName(QStringLiteral("kmessaging"));
    QApplication::setOrganizationDomain(QStringLiteral("damiankantorski.github.io"));
    QApplication::setApplicationDisplayName(QStringLiteral(KMESSAGING_DISPLAY));
    QApplication::setApplicationVersion(QStringLiteral(KMESSAGING_VERSION));
    // the flavour's own entry and icon (kmessaging-dev beside kmessaging); the
    // name above stays, so both share the data and the D-Bus name
    QApplication::setDesktopFileName(QStringLiteral(KMESSAGING_APPID));
    QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral(KMESSAGING_APPID)));
    QApplication::setQuitOnLastWindowClosed(false);
#ifdef Q_OS_WIN
    // Windows' text size on top of the display scale; before anything takes
    // its sizes from the app font
    new WinTextScale(&app);
#endif

    // English plural forms first ("1 chat", not "1 chat(s)"), then the
    // system language's translation over them, then Qt's own ("Close")
    {
        auto *en = new QTranslator(&app);
        if (en->load(QStringLiteral("kmessaging_en"), QStringLiteral(":/i18n")))
            QCoreApplication::installTranslator(en);
        auto *t = new QTranslator(&app);
        if (t->load(QLocale(), QStringLiteral("kmessaging"), QStringLiteral("_"), QStringLiteral(":/i18n")))
            QCoreApplication::installTranslator(t);
        auto *qt = new QTranslator(&app);
        // (the Windows .exe carries Qt's own under :/i18n)
        if (qt->load(QLocale(), QStringLiteral("qt"), QStringLiteral("_"), QLibraryInfo::path(QLibraryInfo::TranslationsPath))
            || qt->load(QLocale(), QStringLiteral("qtbase"), QStringLiteral("_"), QStringLiteral(":/i18n")))
            QCoreApplication::installTranslator(qt);
    }

    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE"))
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));

    // Outside Plasma (Cinnamon, GNOME, ...) the system's icon theme lacks most
    // of the names the window asks for (its buttons would show cut text):
    // Breeze, light or dark after the palette. The AppImage carries it, the
    // .deb asks for it. Any icon the theme at hand lacks comes from Breeze.
#ifdef Q_OS_WIN
    // Windows has no icon theme: Breeze (light and dark) comes built in
    // (KF6::BreezeIcons), picked below like on other desktops
    BreezeIcons::initIcons();
#endif
    if (!qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QStringLiteral("KDE"), Qt::CaseInsensitive)) {
        // the system's light or dark mode (Windows' too), else the palette;
        // again when the mode changes
        const auto pickIcons = [] {
            const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
            const bool dark = scheme == Qt::ColorScheme::Dark
                || (scheme == Qt::ColorScheme::Unknown && QGuiApplication::palette().window().color().lightness() < 128);
            QIcon::setThemeName(dark ? QStringLiteral("breeze-dark") : QStringLiteral("breeze"));
        };
        pickIcons();
        QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, &app, pickIcons);
    }
    QIcon::setFallbackThemeName(QStringLiteral("breeze"));

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption hidden(QStringLiteral("hidden"), QStringLiteral("Start in the tray without a window."));
    parser.addOption(hidden);
    // started again by itself (an update, accounts imported): first the old
    // one has to be gone, it holds the one-instance name
    QCommandLineOption after(QStringLiteral("after"), QStringLiteral("Wait for this process to end first."),
                             QStringLiteral("pid"));
    after.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOption(after);
    parser.process(app);
    if (const qint64 pid = parser.value(after).toLongLong(); pid > 0) {
#ifdef Q_OS_WIN
        if (HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, DWORD(pid))) {
            WaitForSingleObject(h, 30000);
            CloseHandle(h);
        }
#else
        for (int i = 0; i < 300 && (::kill(pid_t(pid), 0) == 0 || errno == EPERM); ++i)
            QThread::msleep(100);
#endif
    }

    // one instance; a second start raises the first. kmessaging and
    // kmessaging-dev register the same name, so the other one is raised too
#ifdef Q_OS_WIN
    SingleInstance service(QStringLiteral("io.github.damiankantorski.kmessaging"));
    if (!service.isPrimary())
        return 0;
#else
    KDBusService service(KDBusService::Unique);
#endif

#ifndef Q_OS_WIN
    // Qt Quick draws with OpenGL here; where there is none (a virtual
    // machine without 3D, a Wayland compositor without EGL for this Qt) it
    // would abort: drawn in software instead, plainer but working
    if (qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND") && qEnvironmentVariableIsEmpty("QSG_RHI_BACKEND")) {
        QOffscreenSurface surface;
        surface.create();
        QOpenGLContext gl;
        if (!gl.create() || !gl.makeCurrent(&surface)) {
            qWarning("OpenGL is not available: drawing in software (QT_QUICK_BACKEND=software)");
            QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
        } else {
            gl.doneCurrent();
        }
    }
#endif
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("thumb"), new ThumbnailProvider);
    // the services before any View looks for them
    new TelegramClient(&app);
    // what the other flavour (dev/stable) left when it went over to this one
    // (its accounts), before the bridge daemon is started
    Updater::takeOverFromOther();
    // networks through kmessaging-bridged (WhatsApp, Messenger, Instagram)
    new Bridges(&app);
    // Session, through libsession-util (when built with it)
    new SessionClient(&app);
    // the disk it takes, kept under the limit in the settings
    new Storage(&app);
    // updates of the Windows install and the AppImage
    new Updater(&app);
#ifdef Q_OS_WIN
    Autostart::refresh();
#endif
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
                     Qt::QueuedConnection);
    engine.loadFromModule("Kmessaging", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;


    // A burst (history sync, a busy group) leaves freed memory parked in the
    // JS heap and in glibc's arenas, where it stays counted against us. Every
    // so often: collect, then hand free pages back to the system.
    auto *trim = new QTimer(&app);
    trim->setInterval(45 * 1000);
    QObject::connect(trim, &QTimer::timeout, &engine, [&engine] {
        engine.collectGarbage();
#if defined(__GLIBC__)
        malloc_trim(0);
#endif
    });
    trim->start();
    // and once shortly after start, when the first sync burst is over
    QTimer::singleShot(15 * 1000, &engine, [&engine] {
        engine.collectGarbage();
#if defined(__GLIBC__)
        malloc_trim(0);
#endif
    });
    // the window comes and goes (Desktop.windowLoaded); once it is gone,
    // its memory: the JS heap, then free pages back to the system
    auto *desktop = engine.singletonInstance<Desktop *>("Kmessaging", "Desktop");
    QObject::connect(desktop, &Desktop::windowUnloaded, &engine, [&engine] {
        QTimer::singleShot(2000, &engine, [&engine] {
            engine.collectGarbage();
            engine.trimComponentCache();
#if defined(__GLIBC__)
            malloc_trim(0);
#endif
        });
    });
#ifdef Q_OS_WIN
    QObject::connect(&service, &SingleInstance::activateRequested, &app, [desktop] { desktop->raise(); });
#else
    QObject::connect(&service, &KDBusService::activateRequested, &app, [desktop](const QStringList &, const QString &) {
        desktop->raise();
    });
#endif

    const int rc = app.exec();
    // The services keep QML callbacks (QJSValue) of requests still under way;
    // freed after the engine they would touch its freed heap (a crash on
    // quit). They go first, while the engine is still there; and before them
    // the window, whose bindings would otherwise trip over them going.
    const auto roots = engine.rootObjects();
    qDeleteAll(roots);
    delete Bridges::instance();
    delete TelegramClient::instance();
    delete SessionClient::instance();
    return rc;
}
