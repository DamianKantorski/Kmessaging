// kmessaging-weblogin on Linux: QtWebEngine, the cookies from its profile's
// QWebEngineCookieStore. A program of its own, so the app does not carry a
// browser engine in its memory. See request.h.

#include "request.h"

#include <QApplication>
#include <QNetworkCookie>
#include <QScreen>
#include <QTimer>
#include <QUrl>
#include <QWebEngineCookieStore>
#include <QWebEngineNewWindowRequest>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>
#include <QWebEngineView>
#include <QRegularExpression>

#include <memory>
#include <sched.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace weblogin;

// Chromium's sandbox needs user namespaces. Ubuntu's AppArmor allows them to
// its own QtWebEngineProcess, not to one in an AppImage, and without them the
// engine refuses to start: only there, and only then, it runs without its
// sandbox (the page is the network's own login, in a window that ends).
static void fitSandbox()
{
    if (!qEnvironmentVariableIsSet("APPDIR") || qEnvironmentVariableIsSet("QTWEBENGINE_DISABLE_SANDBOX"))
        return;
    const pid_t pid = fork();
    if (pid == 0) {
        // allowed, and with rights inside it (AppArmor may take only those)
        const bool ok = unshare(CLONE_NEWUSER) == 0 && unshare(CLONE_NEWPID) == 0;
        _exit(ok ? 0 : 1);
    }
    int status = 0;
    if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        qputenv("QTWEBENGINE_DISABLE_SANDBOX", "1");
        qWarning("weblogin: no user namespaces for this program: Chromium's sandbox is off");
    }
}

int main(int argc, char **argv)
{
    fitSandbox();
    QApplication app(argc, argv);
    // the app's own icon, under Wayland by its desktop file
    QGuiApplication::setDesktopFileName(QStringLiteral(KMESSAGING_APPID));

    const Request req = readRequest(std::cin);
    if (!req.valid()) {
        writeError("failed", "bad request");
        return 2;
    }

    // no name: nothing of it is written to the disk
    QWebEngineProfile profile;
    // the bridge goes on with the session as one browser, so the page sees
    // that one where it says which; else this engine's, without QtWebEngine's
    // name, which sites take for an outdated browser
    static const QRegularExpression qtName(QStringLiteral(" ?QtWebEngine/[0-9.]+"));
    profile.setHttpUserAgent(req.agent.empty() ? profile.httpUserAgent().remove(qtName)
                                               : QString::fromStdString(req.agent));

    Found found;
    bool finished = false;
    QWebEngineCookieStore *store = profile.cookieStore();
    const auto wanted = [&req](const QNetworkCookie &c) {
        const std::string name = c.name().toStdString();
        const std::string domain = c.domain().toLower().toStdString();
        return std::any_of(req.cookies.begin(), req.cookies.end(),
                           [&](const Wanted &w) { return w.name == name && within(domain, w.domain); });
    };
    QObject::connect(store, &QWebEngineCookieStore::cookieAdded, &app, [&](const QNetworkCookie &c) {
        if (wanted(c))
            found[c.name().toStdString()] = c.value().toStdString();
    });
    QObject::connect(store, &QWebEngineCookieStore::cookieRemoved, &app, [&](const QNetworkCookie &c) {
        // (a changed cookie is removed with its old value, then added)
        const auto it = found.find(c.name().toStdString());
        if (wanted(c) && it != found.end() && it->second == c.value().toStdString())
            found.erase(it);
    });

    const auto script = [&profile](const std::string &source, QWebEngineScript::InjectionPoint when) {
        if (source.empty())
            return;
        QWebEngineScript s;
        s.setSourceCode(QString::fromStdString(source));
        s.setInjectionPoint(when);
        s.setWorldId(QWebEngineScript::MainWorld);
        s.setRunsOnSubFrames(false);
        profile.scripts()->insert(s);
    };
    script(req.startScript, QWebEngineScript::DocumentCreation);
    script(req.readyScript, QWebEngineScript::DocumentReady);

    // before the view: the page goes before its profile
    auto view = std::make_unique<QWebEngineView>();
    auto *page = new QWebEnginePage(&profile, view.get());
    view->setPage(page);
    // a link for a new window opens here: there is only this one
    QObject::connect(page, &QWebEnginePage::newWindowRequested, page,
                     [page](QWebEngineNewWindowRequest &r) { page->setUrl(r.requestedUrl()); });
    // whose page it is, always in sight: there is no address bar
    const QString title = QString::fromStdString(req.title);
    const auto retitle = [&view, page, title] {
        const QUrl u = page->url();
        view->setWindowTitle(u.host().isEmpty() ? title : u.scheme() + QStringLiteral("://") + u.host() + QStringLiteral(" — ") + title);
    };
    QObject::connect(page, &QWebEnginePage::urlChanged, page, retitle);
    QObject::connect(page, &QWebEnginePage::renderProcessTerminated, &app,
                     [&](QWebEnginePage::RenderProcessTerminationStatus status, int code) {
        if (finished || status == QWebEnginePage::NormalTerminationStatus)
            return;
        finished = true;
        writeError("failed", "the page's process ended (" + std::to_string(code) + ")");
        QCoreApplication::exit(1);
    });

    // logged in: the address the bridge waits for, with every cookie it needs,
    // twice in a row (the last ones come with the page)
    bool before = false;
    // the zoom the window's width asks for, set again when that changes or
    // another page comes (the engine starts those at 100%)
    double zoom = 0;
    QObject::connect(page, &QWebEnginePage::loadStarted, page, [&zoom] { zoom = 0; });
    const auto fitPage = [&] {
        const double z = zoomFor(view->width());
        if (z != zoom)
            page->setZoomFactor(zoom = z);
    };
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &app, [&] {
        fitPage();
        const bool now = urlMatches(req, page->url().toString(QUrl::FullyEncoded).toStdString()) && complete(req, found);
        if (now && before && !finished) {
            finished = true;
            writeDone(req, found);
            view->close();
        }
        before = now;
    });
    poll.start(700);

    for (const Initial &i : req.initial) {
        QNetworkCookie c(QByteArray::fromStdString(i.name), QByteArray::fromStdString(i.value));
        c.setDomain(QString::fromStdString(i.domain));
        c.setPath(QString::fromStdString(i.path));
        c.setSecure(true);
        store->setCookie(c, QUrl(QString::fromStdString(req.url)));
    }
    const QSize room = QGuiApplication::primaryScreen()->availableSize() * 0.95;
    view->resize(QSize(kWidth, kHeight).boundedTo(room));
    fitPage();
    retitle();
    page->load(QUrl(QString::fromStdString(req.url), QUrl::StrictMode));
    view->show();
    const int code = app.exec();
    if (!finished)
        writeCancel();
    view.reset();
    return code;
}
