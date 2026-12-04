#include "desktop.h"
#include "thumbnails.h"

#include <QTimeZone>

#include <KNotification>
#include <KNotificationReplyAction>
#include <KStatusNotifierItem>
#include <KWindowSystem>

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QLocale>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPixmap>
#include <QStandardPaths>
#include <QWindow>

namespace {
const QString kIcon = QStringLiteral("io.github.damiankantorski.kmessaging");
}

Desktop::Desktop(QObject *parent)
    : QObject(parent)
{
    m_tray = new KStatusNotifierItem(QStringLiteral("kmessaging"), this);
    m_tray->setCategory(KStatusNotifierItem::Communications);
    m_tray->setTitle(QStringLiteral("Kmessaging"));
    m_tray->setIconByName(kIcon);
    m_tray->setToolTip(kIcon, QStringLiteral("Kmessaging"), QString());
    m_tray->setStatus(KStatusNotifierItem::Active);
    connect(m_tray, &KStatusNotifierItem::quitRequested, this, &Desktop::quitRequested);
    // with a window the icon shows and hides it by itself; without one it
    // only asks
    connect(m_tray, &KStatusNotifierItem::activateRequested, this, [this] {
        if (!m_window)
            raise();
    });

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
    for (const auto &n : std::as_const(m_notes))
        if (n)
            n->close();
}

void Desktop::setWindow(QWindow *w)
{
    if (m_window == w)
        return;
    if (m_window)
        disconnect(m_window, nullptr, this, nullptr);
    m_window = w;
    if (m_tray)
        m_tray->setAssociatedWindow(w);
    if (w) {
        connect(w, &QWindow::visibleChanged, this, &Desktop::windowVisibilityChanged);
        connect(w, &QObject::destroyed, this, [this] {
            m_unloadTimer.stop();
            if (m_tray)
                m_tray->setAssociatedWindow(nullptr);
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
}

void Desktop::setWindowLoaded(bool on)
{
    if (m_windowLoaded == on)
        return;
    m_windowLoaded = on;
    Q_EMIT windowLoadedChanged();
    if (!on)
        Q_EMIT windowUnloaded();
}

void Desktop::setUnread(int n)
{
    if (m_unread == n)
        return;
    m_unread = n;
    updateTray();
    // the unread badge on the task manager entry
    QDBusMessage msg = QDBusMessage::createSignal(QStringLiteral("/io/github/damiankantorski/kmessaging"),
                                                  QStringLiteral("com.canonical.Unity.LauncherEntry"),
                                                  QStringLiteral("Update"));
    msg << QStringLiteral("application://io.github.damiankantorski.kmessaging.desktop")
        << QVariantMap{{QStringLiteral("count"), qint64(n)}, {QStringLiteral("count-visible"), n > 0}};
    QDBusConnection::sessionBus().send(msg);
    Q_EMIT unreadChanged();
}

void Desktop::updateTray()
{
    if (!m_tray)
        return;
    if (m_unread > 0) {
        m_tray->setStatus(KStatusNotifierItem::NeedsAttention);
        m_tray->setAttentionIconByName(QStringLiteral("io.github.damiankantorski.kmessaging-unread"));
        m_tray->setToolTip(kIcon, QStringLiteral("Kmessaging"),
                           tr("%n unread message(s)", "", m_unread));
    } else {
        m_tray->setStatus(KStatusNotifierItem::Active);
        m_tray->setToolTip(kIcon, QStringLiteral("Kmessaging"), QString());
    }
}

void Desktop::notify(const QVariantMap &row)
{
    const QString id = row.value(QStringLiteral("id")).toString();
    const QString chatId = row.value(QStringLiteral("chat_id")).toString();
    const QString messageId = row.value(QStringLiteral("message_id")).toString();
    if (auto old = m_notes.take(id))
        old->close();

    auto *n = new KNotification(QStringLiteral("message"), KNotification::CloseOnTimeout);
    n->setComponentName(QStringLiteral("kmessaging"));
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
}

void Desktop::closeNotification(const QString &id)
{
    m_noteOrder.removeAll(id);
    if (auto n = m_notes.take(id))
        n->close();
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
    KWindowSystem::activateWindow(m_window);
    m_window->requestActivate();
}

QUrl Desktop::fileUrl(const QString &path) const
{
    return path.isEmpty() ? QUrl() : QUrl::fromLocalFile(path);
}

QUrl Desktop::thumbUrl(const QString &path) const
{
    return ThumbnailProvider::urlFor(path);
}

QString Desktop::localPath(const QUrl &url) const
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

bool Desktop::fileExists(const QString &path) const
{
    return !path.isEmpty() && QFileInfo::exists(path);
}

void Desktop::openFile(const QString &path) const
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void Desktop::showInFolder(const QString &path) const
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.FileManager1"),
                                                    QStringLiteral("/org/freedesktop/FileManager1"),
                                                    QStringLiteral("org.freedesktop.FileManager1"),
                                                    QStringLiteral("ShowItems"));
    m << QStringList{QUrl::fromLocalFile(path).toString()} << QString();
    if (!QDBusConnection::sessionBus().send(m))
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}

bool Desktop::saveCopy(const QString &path, const QUrl &target) const
{
    const QString dst = target.isLocalFile() ? target.toLocalFile() : target.toString();
    if (QFileInfo::exists(dst))
        QFile::remove(dst);
    return QFile::copy(path, dst);
}

void Desktop::copyText(const QString &text) const
{
    QGuiApplication::clipboard()->setText(text);
}

QString Desktop::mimeOf(const QString &path) const
{
    return QMimeDatabase().mimeTypeForFile(path).name();
}

QString Desktop::formatSize(double bytes) const
{
    return QLocale().formattedDataSize(qint64(bytes), 1, QLocale::DataSizeTraditionalFormat);
}

QString Desktop::formatDuration(double ms) const
{
    const qint64 s = qint64(ms / 1000.0 + 0.5);
    if (s >= 3600)
        return QStringLiteral("%1:%2:%3").arg(s / 3600).arg((s / 60) % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

namespace {
// Local time through a QTimeZone kept for the session: plain local-time
// QDateTimes call tzset() on every conversion, and every bubble formats a
// time or two as it scrolls in.
const QTimeZone &localZone()
{
    // by its IANA id: systemTimeZone() can hand back the LocalTime zone,
    // which converts through the C library again (tzset each time)
    static const QTimeZone tz = [] {
        QTimeZone z(QTimeZone::systemTimeZoneId());
        return z.isValid() ? z : QTimeZone::systemTimeZone();
    }();
    return tz;
}

QDateTime localTime(double ms)
{
    return QDateTime::fromMSecsSinceEpoch(qint64(ms), localZone());
}

QDate localToday()
{
    return QDateTime::currentDateTime(localZone()).date();
}
} // namespace

bool Desktop::sameDay(double a, double b) const
{
    return localTime(a).date() == localTime(b).date();
}

QString Desktop::formatTime(double ms) const
{
    return QLocale().toString(localTime(ms).time(), QLocale::ShortFormat);
}

QString Desktop::formatDay(double ms) const
{
    const QDate d = localTime(ms).date();
    const QDate today = localToday();
    if (d == today)
        return tr("Today");
    if (d == today.addDays(-1))
        return tr("Yesterday");
    if (d.daysTo(today) < 7)
        return QLocale().dayName(d.dayOfWeek(), QLocale::LongFormat);
    return QLocale().toString(d, QLocale::LongFormat);
}

QString Desktop::formatListTime(double ms) const
{
    if (ms <= 0)
        return {};
    const QDateTime t = localTime(ms);
    const QDate today = localToday();
    if (t.date() == today)
        return QLocale().toString(t.time(), QLocale::ShortFormat);
    if (t.date() == today.addDays(-1))
        return tr("Yesterday");
    if (t.date().daysTo(today) < 7)
        return QLocale().dayName(t.date().dayOfWeek(), QLocale::ShortFormat);
    return QLocale().toString(t.date(), QLocale::ShortFormat);
}

QString Desktop::territory() const
{
    return QLocale::territoryToCode(QLocale::system().territory());
}

int Desktop::keyboardModifiers() const
{
    return int(QGuiApplication::queryKeyboardModifiers());
}

double Desktop::now() const
{
    return double(QDateTime::currentMSecsSinceEpoch());
}

QString Desktop::clipboardImageToFile() const
{
    const QMimeData *md = QGuiApplication::clipboard()->mimeData();
    if (!md || !md->hasImage())
        return {};
    const QImage img = qvariant_cast<QImage>(md->imageData());
    if (img.isNull())
        return {};
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(dir);
    const QString path = QDir(dir).filePath(QStringLiteral("paste-%1.png").arg(QDateTime::currentMSecsSinceEpoch()));
    return img.save(path, "PNG") ? path : QString();
}
