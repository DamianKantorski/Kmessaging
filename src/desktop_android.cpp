// The parts of Desktop that a computer has in desktop_tray.cpp, on Android: no
// tray, the system's notifications, one window that stays.
#include "desktop.h"

#include "androidplatform.h"
#include "sounds.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QThreadPool>
#include <QTimer>

Desktop::Desktop(QObject *parent)
    : QObject(parent)
{
    // the core alone, in the service (CoreService.java)
    m_windowLoaded = !QCoreApplication::arguments().contains(QStringLiteral("--hidden"));
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &Desktop::clipboardChanged);
    if (auto *p = AndroidPlatform::instance()) {
        connect(p, &AndroidPlatform::chatAsked, this, [this](const QString &chat) {
            raise();
            Q_EMIT notificationActivated(chat);
        });
        connect(p, &AndroidPlatform::picked, this, [this](const QStringList &paths, bool shot) {
            // (the camera app leaves a picture taken for another only to it)
            if (shot)
                for (const QString &path : paths)
                    QThreadPool::globalInstance()->start([path, mime = mimeOf(path)] { AndroidPlatform::toGallery(path, mime); });
            Q_EMIT filesPicked(paths, shot);
        });
        connect(p, &AndroidPlatform::answered, this, [this](const QString &chat, const QString &text) {
            Q_EMIT notificationReplied(chat, QString(), text);
        });
        // (once the QML that listens is there)
        QTimer::singleShot(0, this, [this, p] {
            if (const QString chat = p->listen(); !chat.isEmpty())
                Q_EMIT notificationActivated(chat);
        });
    }
}

Desktop::~Desktop() = default;

void Desktop::setWindow(QWindow *w)
{
    if (m_window == w)
        return;
    m_window = w;
    Q_EMIT windowChanged();
}

void Desktop::windowVisibilityChanged() {}

void Desktop::setUnread(int n)
{
    if (m_unread == n)
        return;
    m_unread = n;
    Q_EMIT unreadChanged();
}

void Desktop::updateTray() {}

void Desktop::setTrayToolTip(const QString &) {}

void Desktop::notify(const QVariantMap &row, const QString &service)
{
    const bool systemSound = Sounds::instance()->systemSound(service);
    if (!systemSound)
        Sounds::instance()->play(service);
    QString body = row.value(QStringLiteral("body")).toString();
    if (body.isEmpty())
        body = tr("%n new message(s)", "", row.value(QStringLiteral("count")).toInt());
    AndroidPlatform::notify(row.value(QStringLiteral("chat_id")).toString(), row.value(QStringLiteral("title")).toString(), body,
                            row.value(QStringLiteral("avatar_path")).toString(), systemSound);
}

void Desktop::closeNotification(const QString &id)
{
    // (a row's id is its chat's)
    AndroidPlatform::closeNotification(id);
}

void Desktop::raise()
{
    if (m_window)
        m_window->requestActivate();
}

void Desktop::showInFolder(const QString &path) const
{
    openFile(path);
}
