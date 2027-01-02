#include <QtGlobal>
#ifdef Q_OS_ANDROID
#include <QGuiApplication>
using Application = QGuiApplication;
#else
#include <QApplication>
using Application = QApplication;
#endif
#include <QPalette>
#include <QStyleHints>
#include <QCommandLineParser>
#include <QFontDatabase>
#include <QIcon>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QLibraryInfo>
#include <QLocale>
#include <QQmlApplicationEngine>
#ifdef Q_OS_ANDROID
#include <Kirigami/Platform/Units>
#endif
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTranslator>

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#if defined(__GLIBC__)
#include <malloc.h>
#endif
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <QTimer>

#ifdef Q_OS_WIN
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include "singleinstance.h"
#include "wintextscale.h"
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
#elif !defined(Q_OS_ANDROID)
#include <KDBusService>
#include <cerrno>
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>
#include <QSocketNotifier>
#endif
#include <QThread>

#include "applog.h"
#include "crashwatch.h"
#ifdef Q_OS_ANDROID
#include "androidplatform.h"
#else
#include "autostart.h"
#include "desktopplatform.h"
#endif
#include "desktop.h"
#include "memorylog.h"
#include "settings.h"
#include "skins.h"
#include "sounds.h"
#include "telegram/telegram.h"
#include "bridge/bridge.h"
#include "session/session.h"
#include "keywallet.h"
#include "linked/linkedchats.h"
#include "privatefiles.h"
#include "storage.h"
#include "updater.h"
#include "thumbnails.h"

#if !defined(Q_OS_WIN) && !defined(Q_OS_ANDROID)
// a logout, `kill`, Ctrl+C: a quit like any other, so that the bridge and the
// databases are closed (a second one ends it at once)
static int s_quitPipe[2];
static void quitOnSignals()
{
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, s_quitPipe) != 0)
        return;
    auto *told = new QSocketNotifier(s_quitPipe[1], QSocketNotifier::Read, qApp);
    QObject::connect(told, &QSocketNotifier::activated, qApp, [told] {
        told->setEnabled(false);
        QCoreApplication::quit();
    });
    struct sigaction sa{};
    sa.sa_handler = [](int) {
        if (::write(s_quitPipe[0], "q", 1) < 0) {
        }
    };
    sa.sa_flags = SA_RESETHAND | SA_RESTART | SA_ONSTACK;
    for (int s : {SIGTERM, SIGINT, SIGHUP})
        ::sigaction(s, &sa, nullptr);
}
#endif

// kmcore's QML types: its registration is linked in only when asked for
extern void qml_register_types_Kmessaging_Core();

static int run(int argc, char *argv[])
{
#if defined(__GLIBC__)
    // glibc gives each thread that allocates an arena of its own, up to 8 per
    // core; TDLib, the image loaders and the render thread made 15 of them,
    // each keeping its own free pages. A few shared ones hold far less.
    // Before any thread starts.
    mallopt(M_ARENA_MAX, 4);
    // A picture's buffer is freed soon after it was needed. glibc takes the
    // first such as a sign to keep the next ones (up to 32 MB each) in its
    // arenas, where they stay after it; fixed, the limit sends each back to
    // the system at once.
    mallopt(M_MMAP_THRESHOLD, 256 * 1024);
#endif
#ifdef PR_SET_THP_DISABLE
    // where the system gives every program huge pages (2 MB at a time), a few
    // kB in use keep the whole page, and what malloc_trim() gives back below
    // is filled up again: tens of MB for nothing. What this app starts has it
    // too, which does no harm.
    prctl(PR_SET_THP_DISABLE, 1, 0, 0, 0);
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

    // Animations by the clock, not by counted frames: Qt moves them on by a
    // frame's time at each one, as long as the screen it was told of, and where
    // frames are late or the screen is another they went slower or faster
    if (!qEnvironmentVariableIsSet("QSG_USE_SIMPLE_ANIMATION_DRIVER"))
        qputenv("QSG_USE_SIMPLE_ANIMATION_DRIVER", "1");

    applog::start();
#ifdef Q_OS_ANDROID
    if (argc > 1 && std::strcmp(argv[argc - 1], "--hidden") == 0)
        AndroidPlatform::inService();
#endif
    // Kirigami's desktop style needs QApplication (QStyle); a phone has another
    Application app(argc, argv);
    // Qt has just taken the system's locale; FFmpeg reads numbers with
    // strtod(), and where the comma is the decimal separator it takes the one
    // in "min(1920,iw)" for part of the number. What the user sees goes
    // through QLocale, which this does not touch.
    std::setlocale(LC_NUMERIC, "C");
    // domain + name make the D-Bus name KDBusService registers: exactly the
    // app id (io.github.damiankantorski.kmessaging), the one name a Flatpak
    // sandbox lets an app own unasked
    Application::setApplicationName(QStringLiteral("kmessaging"));
    Application::setOrganizationDomain(QStringLiteral("damiankantorski.github.io"));
    Application::setApplicationDisplayName(QStringLiteral(KMESSAGING_DISPLAY));
    Application::setApplicationVersion(QStringLiteral(KMESSAGING_VERSION));
    // the flavour's own entry and icon (kmessaging-dev beside kmessaging); the
    // name above stays, so both share the settings and the D-Bus name
    Application::setDesktopFileName(QStringLiteral(KMESSAGING_APPID));
#ifdef Q_OS_WIN
    // (the settings and other dialogs don't take the program's)
    Application::setWindowIcon(QIcon(QStringLiteral(":/appicons/" KMESSAGING_APPID ".svg")));
#else
    Application::setWindowIcon(QIcon::fromTheme(QStringLiteral(KMESSAGING_APPID)));
#endif
    Application::setQuitOnLastWindowClosed(false);
#ifdef Q_OS_ANDROID
    AndroidPlatform::followTextSize();
#endif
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
        // (the program carries Qt's own under :/i18n: CMakeLists.txt)
        if (qt->load(QLocale(), QStringLiteral("qt"), QStringLiteral("_"), QLibraryInfo::path(QLibraryInfo::TranslationsPath))
            || qt->load(QLocale(), QStringLiteral("qtbase"), QStringLiteral("_"), QStringLiteral(":/i18n")))
            QCoreApplication::installTranslator(qt);
    }

    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
#ifdef Q_OS_ANDROID
        // (android/qml/Phone: Material's controls in the palette's colours)
        QQuickStyle::setStyle(QStringLiteral("Kmessaging.Phone"));
        QQuickStyle::setFallbackStyle(QStringLiteral("Material"));
#else
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
#endif
    }

    // The icons are the app's own, the same on every system: built in
    // (assets/icons, from the Nordic-Slot theme), light or dark after the
    // colours (Skins picks). All the app and its libraries ask for is among
    // them; for anything else on Linux there is the system's Breeze, when it
    // has one. Windows and the AppImage have only them.
    QIcon::setFallbackThemeName(QStringLiteral("breeze"));
#ifdef Q_OS_ANDROID
    // the letters people dress their names up with (mathematical bold,
    // script...): Android has them in one of two fonts of the same name, and Qt
    // finds the other. They count as of the script before them
    if (const int id = QFontDatabase::addApplicationFont(QStringLiteral(":/letters-font/KmessagingLetters.ttf")); id >= 0) {
        for (const QString &family : QFontDatabase::applicationFontFamilies(id)) {
            QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_Common, family);
            QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_Latin, family);
        }
    }
#endif
    // before anything is written there
    privatefiles::protect(privatefiles::folders());
    // before the first window: its colours, and the sound that goes with them
    new Sounds(&app);
    new Skins(&app);

    if (crashwatch::isWindow()) {
        Application::setQuitOnLastWindowClosed(true);
        QQmlApplicationEngine engine;
        engine.loadFromModule("Kmessaging", "CrashWindow");
        return engine.rootObjects().isEmpty() ? 1 : app.exec();
    }

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption hidden(QStringLiteral("hidden"), QStringLiteral("Start in the tray without a window."));
    parser.addOption(hidden);
    QCommandLineOption mobile(QStringLiteral("mobile"), QStringLiteral("Laid out as on a phone."));
    parser.addOption(mobile);
    // started again by itself (an update, accounts imported): first the old
    // one has to be gone, it holds the one-instance name
    QCommandLineOption after(QStringLiteral("after"), QStringLiteral("Wait for this process to end first."),
                             QStringLiteral("pid"));
    after.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOption(after);
    parser.process(app);
    if (parser.isSet(mobile))
        Desktop::setPhone(true);
    // a menu under a held finger: Android's own half a second feels late
    if (Desktop::isPhone())
        QGuiApplication::styleHints()->setMousePressAndHoldInterval(300);
#ifndef Q_OS_ANDROID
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
#endif

    // one instance; a second start raises the first. kmessaging and
    // kmessaging-dev register the same name, so the other one is raised too
#ifdef Q_OS_WIN
    SingleInstance service(QStringLiteral("io.github.damiankantorski.kmessaging"));
    if (!service.isPrimary())
        return 0;
#elif !defined(Q_OS_ANDROID)
    KDBusService service(KDBusService::Unique);
    quitOnSignals();
#endif
    crashwatch::watch();

#if !defined(Q_OS_WIN) && !defined(Q_OS_ANDROID)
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
    qml_register_types_Kmessaging_Core();
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("thumb"), new ThumbnailProvider);
#ifdef Q_OS_ANDROID
    // as round as Android's own (Kirigami's are a desktop's 5 px)
    if (auto *units = engine.singletonInstance<Kirigami::Platform::Units *>("org.kde.kirigami.platform", "Units"))
        units->setcornerRadius(12);
#endif
#ifdef Q_OS_ANDROID
    AndroidPlatform platform;
#else
    DesktopPlatform platform;
#endif
    Platform::set(&platform);
    // the databases' keys, when the wallet has them: before the services
    new KeyWallet(&app);
    // what the other flavour (dev/stable) left when it went over to this one
    // (its accounts), before anything opens them
    Updater::takeOverFromOther();
    // the services before any View looks for them
    new TelegramClient(&app);
    // networks through the bridge (WhatsApp, Messenger, Instagram)
    new Bridges(&app);
    // Session, through libsession-util (when built with it)
    new SessionClient(&app);
    // chats of several networks linked in one, over all of the above
    new LinkedChats(&app);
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
    // it died the last time and could not say so then
    if (crashwatch::takeUnseen())
        engine.loadFromModule("Kmessaging", "CrashWindow");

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
    memorylog::start(&engine);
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
#elif !defined(Q_OS_ANDROID)
    QObject::connect(&service, &KDBusService::activateRequested, &app, [desktop](const QStringList &, const QString &) {
        desktop->raise();
    });
#endif

#ifdef Q_OS_ANDROID
    AndroidPlatform::ready();
#endif
    const int rc = app.exec();
    crashwatch::finished();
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

int main(int argc, char *argv[])
{
    if (!crashwatch::start(argc, argv))
        return 0;
    const int rc = run(argc, argv);
    // Everything of ours is gone and saved by now. With TDLib's threads still
    // at work the rest of an exit would end in its abort(): without it, then
#ifdef Q_OS_ANDROID
    // (the process stays for the service otherwise, without its core)
    const bool atOnce = true;
#else
    const bool atOnce = TelegramClient::leftRunning();
#endif
    if (atOnce) {
        std::fflush(nullptr);
        std::_Exit(rc);
    }
    return rc;
}
