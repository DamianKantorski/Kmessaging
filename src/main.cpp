#include <QApplication>
#include <QPalette>
#include <QCommandLineParser>
#include <QIcon>
#include <QLibraryInfo>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTranslator>

#include <memory>

#if defined(__GLIBC__)
#include <malloc.h>
#endif
#include <QTimer>

#include <KDBusService>

#include "client.h"
#include "desktop.h"
#include "settings.h"
#include "telegram.h"
#include "bridge.h"
#include "thumbnails.h"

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

    // Kirigami's desktop style needs QApplication (QStyle)
    QApplication app(argc, argv);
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
        if (qt->load(QLocale(), QStringLiteral("qt"), QStringLiteral("_"), QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
            QCoreApplication::installTranslator(qt);
    }

    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE"))
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));

    // Outside Plasma (Cinnamon, GNOME, ...) the system's icon theme lacks most
    // of the names the window asks for (its buttons would show cut text):
    // Breeze, light or dark after the palette. The AppImage carries it, the
    // .deb asks for it. Any icon the theme at hand lacks comes from Breeze.
    if (!qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QStringLiteral("KDE"), Qt::CaseInsensitive)) {
        const bool dark = QGuiApplication::palette().window().color().lightness() < 128;
        QIcon::setThemeName(dark ? QStringLiteral("breeze-dark") : QStringLiteral("breeze"));
    }
    QIcon::setFallbackThemeName(QStringLiteral("breeze"));

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption hidden(QStringLiteral("hidden"), QStringLiteral("Start in the tray without a window."));
    parser.addOption(hidden);
    parser.addPositionalArgument(QStringLiteral("url"), QStringLiteral("A whatevr:// link to open."));
    parser.process(app);

    // one instance; a second start raises the first. kmessaging and
    // kmessaging-dev register the same name, so the other one is raised too
    KDBusService service(KDBusService::Unique);

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("thumb"), new ThumbnailProvider);
    // both services before any View looks for them
    new Client(&app);
    new TelegramClient(&app);
    // networks through kmessaging-bridged (Messenger, ...)
    new Bridges(&app);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
                     Qt::QueuedConnection);
    engine.loadFromModule("Kmessaging", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;

    auto *client = engine.singletonInstance<Client *>("Kmessaging", "Client");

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
    auto handleArgs = [client](const QStringList &args, const QString &) {
        for (const QString &a : args) {
            if (a.startsWith(QLatin1String("whatevr://")) || a.startsWith(QLatin1String("whatevr-dev://")))
                client->call(QStringLiteral("link_open"), {{QStringLiteral("url"), a}});
        }
    };
    QObject::connect(&service, &KDBusService::activateRequested, &app, [desktop, handleArgs](const QStringList &args, const QString &cwd) {
        desktop->raise();
        handleArgs(args.mid(1), cwd);
    });
    if (!parser.positionalArguments().isEmpty()) {
        const QStringList pos = parser.positionalArguments();
        auto done = std::make_shared<bool>(false);
        QObject::connect(client, &Client::connectedChanged, &app, [client, pos, handleArgs, done] {
            if (client->connected() && !*done) {
                *done = true;
                handleArgs(pos, {});
            }
        });
    }

    const int rc = app.exec();
    // The services keep QML callbacks (QJSValue) of requests still under way;
    // freed after the engine they would touch its freed heap (a crash on
    // quit). They go first, while the engine is still there; and before them
    // the window, whose bindings would otherwise trip over them going.
    const auto roots = engine.rootObjects();
    qDeleteAll(roots);
    delete Bridges::instance();
    delete TelegramClient::instance();
    delete Client::instance();
    return rc;
}
