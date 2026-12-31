// The parts of Desktop that are a computer's own: the tray icon,
// notifications, the window brought to the front, the file manager. A phone's
// are in desktop_android.cpp.
#include "desktop.h"
#include "crashwatch.h"
#include "sounds.h"
#ifdef Q_OS_WIN
#include "wintaskbar.h"
#else
#include <KNotification>
#include <KNotificationReplyAction>
#include <KStatusNotifierItem>
#include <KWindowSystem>
#endif

#include <QClipboard>
#include <QCoreApplication>
#ifndef Q_OS_WIN
#include <QDBusConnection>
#include <QDBusMessage>
#endif
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QPixmap>
#include <QProcess>
#include <QTimer>
#ifdef Q_OS_WIN
#include <QMenu>
#include <QSystemTrayIcon>
#endif
#include <QWindow>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#endif

namespace {
const QString kIcon = QStringLiteral(KMESSAGING_APPID);
const QString kUnreadIcon = QStringLiteral(KMESSAGING_APPID "-unread");

// Plasma finds the icons by name (and themes may restyle them). Other trays
// (Cinnamon's, GNOME's extensions) look the name up in their own theme, which
// knows nothing of an AppImage's icons: they get the picture itself.
bool trayByName()
{
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QStringLiteral("KDE"), Qt::CaseInsensitive)
        && qEnvironmentVariableIsEmpty("APPIMAGE");
}

QIcon trayIcon(const QString &name)
{
    return QIcon(QStringLiteral(":/appicons/%1.svg").arg(name));
}

#ifdef Q_OS_WIN
// QSystemTrayIcon::showMessage() without Windows' own sound, which it has no
// way to leave out: the same message on the same tray icon, through Qt's
// hidden window for it (so a click still comes as messageClicked). False when
// that window isn't found.
bool silentToast(const QString &title, const QString &body, const QIcon &icon)
{
    HWND window = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM out) -> BOOL {
        wchar_t name[128] = {};
        GetClassNameW(w, name, 127);
        if (!QString::fromWCharArray(name).contains(QLatin1String("TrayIconMessageWindow")))
            return TRUE;
        *reinterpret_cast<HWND *>(out) = w;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&window));
    if (!window)
        return false;
    NOTIFYICONDATAW d = {};
    d.cbSize = sizeof(d);
    d.uVersion = NOTIFYICON_VERSION_4;
    d.hWnd = window;
    d.uID = 0;   // Qt's
    d.uFlags = NIF_INFO | NIF_SHOWTIP;
    d.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON | NIIF_NOSOUND;
    d.uTimeout = 8000;
    title.left(63).toWCharArray(d.szInfoTitle);
    // (an empty text would take the message away)
    (body.isEmpty() ? QStringLiteral(" ") : body.left(255)).toWCharArray(d.szInfo);
    const int size = GetSystemMetrics(SM_CXICON);
    d.hBalloonIcon = icon.pixmap(QSize(size, size)).toImage().toHICON();
    const bool ok = Shell_NotifyIconW(NIM_MODIFY, &d);
    // Windows reads the icon after this has returned, and shows no message at
    // all when it is gone by then
    if (HICON used = d.hBalloonIcon)
        QTimer::singleShot(60000, qApp, [used] { DestroyIcon(used); });
    return ok;
}
#endif
}

Desktop::Desktop(QObject *parent)
    : QObject(parent)
{
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &Desktop::clipboardChanged);
    // (the window after a crash is only that)
    if (crashwatch::isWindow())
        return;
#ifdef Q_OS_WIN
    m_byName = false;
    m_tray = new QSystemTrayIcon(trayIcon(kIcon), this);
    m_trayMenu = new QMenu;
    m_trayMenu->addAction(tr("Open Kmessaging"), this, &Desktop::raise);
    m_trayMenu->addSeparator();
    m_trayMenu->addAction(QIcon::fromTheme(QStringLiteral("application-exit")), tr("Quit"), this, &Desktop::quitRequested);
    m_tray->setContextMenu(m_trayMenu);
    // a click shows the window, or hides it when it is the one in front
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason why) {
        if (why != QSystemTrayIcon::Trigger && why != QSystemTrayIcon::DoubleClick)
            return;
        if (m_window && m_window->isVisible() && m_window->isActive())
            m_window->hide();
        else
            raise();
    });
    connect(m_tray, &QSystemTrayIcon::messageClicked, this, [this] {
        raise();
        if (!m_toastChat.isEmpty())
            Q_EMIT notificationActivated(m_toastChat);
    });
    setTrayToolTip(QString());
    m_tray->show();
#else
    m_tray = new KStatusNotifierItem(QStringLiteral("kmessaging"), this);
    m_tray->setCategory(KStatusNotifierItem::Communications);
    m_tray->setTitle(QStringLiteral("Kmessaging"));
    m_byName = trayByName();
    if (m_byName)
        m_tray->setIconByName(kIcon);
    else
        m_tray->setIconByPixmap(trayIcon(kIcon));
    setTrayToolTip(QString());
    m_tray->setStatus(KStatusNotifierItem::Active);
    connect(m_tray, &KStatusNotifierItem::quitRequested, this, &Desktop::quitRequested);
    // with a window the icon shows and hides it by itself; without one it
    // only asks
    connect(m_tray, &KStatusNotifierItem::activateRequested, this, [this] {
        if (!m_window)
            raise();
    });
#endif

    m_windowLoaded = !QCoreApplication::arguments().contains(QStringLiteral("--hidden"));
    // long enough to come back from a short look elsewhere without waiting;
    // KMESSAGING_UNLOAD_SECS for testing
    bool ok = false;
    const int secs = qEnvironmentVariableIntValue("KMESSAGING_UNLOAD_SECS", &ok);
    m_unloadTimer.setSingleShot(true);
    m_unloadTimer.setInterval((ok && secs > 0 ? secs : 120) * 1000);
    connect(&m_unloadTimer, &QTimer::timeout, this, [this] {
        if (m_window && !m_window->isVisible())
            setWindowLoaded(false);
    });
}

Desktop::~Desktop()
{
#ifdef Q_OS_WIN
    delete m_trayMenu;
#else
    for (const auto &n : std::as_const(m_notes))
        if (n)
            n->close();
#endif
}

void Desktop::setWindow(QWindow *w)
{
    if (m_window == w)
        return;
    if (m_window)
        disconnect(m_window, nullptr, this, nullptr);
    m_window = w;
#ifndef Q_OS_WIN
    if (m_tray)
        m_tray->setAssociatedWindow(w);
#endif
    if (w) {
        connect(w, &QWindow::visibleChanged, this, &Desktop::windowVisibilityChanged);
        connect(w, &QObject::destroyed, this, [this] {
            m_unloadTimer.stop();
#ifndef Q_OS_WIN
            if (m_tray)
                m_tray->setAssociatedWindow(nullptr);
#endif
            Q_EMIT windowChanged();
        });
        windowVisibilityChanged();
        if (m_raisePending) {
            m_raisePending = false;
            // once it is on screen and can take the focus
            QTimer::singleShot(0, this, &Desktop::raise);
        }
    }
    Q_EMIT windowChanged();
}

void Desktop::windowVisibilityChanged()
{
    // hidden to the tray: let it go after a while; back on screen: keep it
    if (m_window && !m_window->isVisible() && m_tray)
        m_unloadTimer.start();
    else
        m_unloadTimer.stop();
#ifdef Q_OS_WIN
    // a taskbar button made anew has no overlay of its own
    if (m_window && m_window->isVisible())
        WinTaskbar::setBadge(m_window, m_unread);
#endif
}

void Desktop::setUnread(int n)
{
    if (m_unread == n)
        return;
    m_unread = n;
    updateTray();
    // the unread badge on the task manager entry
#ifdef Q_OS_WIN
    WinTaskbar::setBadge(m_window, n);
#else
    QDBusMessage msg = QDBusMessage::createSignal(QStringLiteral("/io/github/damiankantorski/kmessaging"),
                                                  QStringLiteral("com.canonical.Unity.LauncherEntry"),
                                                  QStringLiteral("Update"));
    msg << QStringLiteral("application://" KMESSAGING_APPID ".desktop")
        << QVariantMap{{QStringLiteral("count"), qint64(n)}, {QStringLiteral("count-visible"), n > 0}};
    QDBusConnection::sessionBus().send(msg);
#endif
    Q_EMIT unreadChanged();
}

void Desktop::updateTray()
{
    if (!m_tray)
        return;
#ifdef Q_OS_WIN
    m_tray->setIcon(trayIcon(m_unread > 0 ? kUnreadIcon : kIcon));
    setTrayToolTip(m_unread > 0 ? tr("%n unread message(s)", "", m_unread) : QString());
#else
    if (m_unread > 0) {
        m_tray->setStatus(KStatusNotifierItem::NeedsAttention);
        if (m_byName)
            m_tray->setAttentionIconByName(kUnreadIcon);
        else
            m_tray->setAttentionIconByPixmap(trayIcon(kUnreadIcon));
        setTrayToolTip(tr("%n unread message(s)", "", m_unread));
    } else {
        m_tray->setStatus(KStatusNotifierItem::Active);
        setTrayToolTip(QString());
    }
#endif
}

void Desktop::setTrayToolTip(const QString &subTitle)
{
#ifdef Q_OS_WIN
    m_tray->setToolTip(subTitle.isEmpty() ? QStringLiteral("Kmessaging") : QStringLiteral("Kmessaging\n") + subTitle);
#else
    if (m_byName)
        m_tray->setToolTip(kIcon, QStringLiteral("Kmessaging"), subTitle);
    else
        m_tray->setToolTip(trayIcon(kIcon), QStringLiteral("Kmessaging"), subTitle);
#endif
}

void Desktop::notify(const QVariantMap &row, const QString &service)
{
    const bool systemSound = Sounds::instance()->systemSound(service);
    if (!systemSound)
        Sounds::instance()->play(service);
    const QString chatId = row.value(QStringLiteral("chat_id")).toString();
#ifdef Q_OS_WIN
    if (m_tray) {
        QString body = row.value(QStringLiteral("body")).toString();
        if (body.isEmpty())
            body = tr("%n new message(s)", "", row.value(QStringLiteral("count")).toInt());
        m_toastChat = chatId;
        const QString title = row.value(QStringLiteral("title")).toString();
        if (systemSound || !silentToast(title, body, trayIcon(kIcon)))
            m_tray->showMessage(title, body, trayIcon(kIcon), 8000);
    }
#else
    const QString id = row.value(QStringLiteral("id")).toString();
    const QString messageId = row.value(QStringLiteral("message_id")).toString();
    if (auto old = m_notes.take(id))
        old->close();

    auto *n = new KNotification(systemSound ? QStringLiteral("message") : QStringLiteral("messageOwnSound"), KNotification::CloseOnTimeout);
    n->setComponentName(QStringLiteral(KMESSAGING_EXE));   // its .notifyrc
    n->setTitle(row.value(QStringLiteral("title")).toString().toHtmlEscaped());
    QString body = row.value(QStringLiteral("body")).toString();
    const int count = row.value(QStringLiteral("count")).toInt();
    if (body.isEmpty())
        body = tr("%n new message(s)", "", count);
    n->setText(body.toHtmlEscaped());
    // decode the avatar at popup size: the daemon's are 640x640 (1.6 MB each
    // as pixels), and every live notification keeps its own copy
    const QString avatar = row.value(QStringLiteral("avatar_path")).toString();
    QImage img;
    if (!avatar.isEmpty()) {
        QImageReader reader(avatar);
        const QSize sz = reader.size();
        if (sz.isValid() && (sz.width() > 128 || sz.height() > 128))
            reader.setScaledSize(sz.scaled(128, 128, Qt::KeepAspectRatio));
        img = reader.read();
    }
    if (!img.isNull())
        n->setPixmap(QPixmap::fromImage(img));
    else
        n->setIconName(kIcon);
    if (m_window)
        n->setWindow(m_window);

    KNotificationAction *open = n->addDefaultAction(tr("Open chat"));
    connect(open, &KNotificationAction::activated, this, [this, n, chatId] {
        const QString token = n->xdgActivationToken();
        if (!token.isEmpty())
            KWindowSystem::setCurrentXdgActivationToken(token);
        raise();
        Q_EMIT notificationActivated(chatId);
    });

    auto reply = std::make_unique<KNotificationReplyAction>(tr("Reply"));
    reply->setPlaceholderText(tr("Reply…"));
    reply->setFallbackBehavior(KNotificationReplyAction::FallbackBehavior::UseRegularAction);
    connect(reply.get(), &KNotificationReplyAction::replied, this, [this, chatId, messageId](const QString &text) {
        Q_EMIT notificationReplied(chatId, messageId, text);
    });
    connect(reply.get(), &KNotificationReplyAction::activated, this, [this, chatId] {
        raise();
        Q_EMIT notificationActivated(chatId);
    });
    n->setReplyAction(std::move(reply));

    connect(n, &KNotification::closed, this, [this, id, n] {
        if (m_notes.value(id) == n) {
            m_notes.remove(id);
            m_noteOrder.removeAll(id);
        }
    });
    m_notes.insert(id, n);
    m_noteOrder.removeAll(id);
    m_noteOrder.append(id);
    // a burst over many chats: keep the newest few, close the rest
    while (m_noteOrder.size() > 10) {
        const QString oldest = m_noteOrder.takeFirst();
        if (auto old = m_notes.take(oldest))
            old->close();
    }
    n->sendEvent();
#endif
}

void Desktop::closeNotification(const QString &id)
{
    m_noteOrder.removeAll(id);
#ifndef Q_OS_WIN
    if (auto n = m_notes.take(id))
        n->close();
#endif
}

void Desktop::raise()
{
    if (!m_window) {
        // made first; raised when it registers itself (setWindow)
        m_raisePending = true;
        setWindowLoaded(true);
        return;
    }
    m_unloadTimer.stop();
    m_window->show();
    if (m_window->windowStates() & Qt::WindowMinimized)
        m_window->setWindowStates(m_window->windowStates() & ~Qt::WindowMinimized);
#ifdef Q_OS_WIN
    m_window->raise();
#else
    KWindowSystem::activateWindow(m_window);
#endif
    m_window->requestActivate();
}

void Desktop::showInFolder(const QString &path) const
{
#ifdef Q_OS_WIN
    // Explorer with the file selected
    QProcess::startDetached(QStringLiteral("explorer.exe"),
                            {QStringLiteral("/select,"), QDir::toNativeSeparators(path)});
#else
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.FileManager1"),
                                                    QStringLiteral("/org/freedesktop/FileManager1"),
                                                    QStringLiteral("org.freedesktop.FileManager1"),
                                                    QStringLiteral("ShowItems"));
    m << QStringList{QUrl::fromLocalFile(path).toString()} << QString();
    if (!QDBusConnection::sessionBus().send(m))
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
#endif
}
