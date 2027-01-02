// Plasma integration: notifications with inline reply, the tray icon, and a
// few helpers QML lacks (file urls, clipboard, sizes, mime types).
#pragma once

#include <QHash>
#include <QSet>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QQmlEngine>
#include <QUrl>
#include <QWindow>

#ifdef Q_OS_WIN
class QMenu;
class QSystemTrayIcon;
#elif !defined(Q_OS_ANDROID)
class KNotification;
class KStatusNotifierItem;
#endif

class Desktop : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QWindow *window READ window WRITE setWindow NOTIFY windowChanged)
    Q_PROPERTY(int unread READ unread WRITE setUnread NOTIFY unreadChanged)
    Q_PROPERTY(bool trayAvailable READ trayAvailable CONSTANT)
    // laid out for a phone: always on one, on a computer with --mobile
    Q_PROPERTY(bool phone READ phone CONSTANT)
    // Whether the window should exist. It is let go after a while hidden in
    // the tray (its tabs, lists and pictures are most of our memory) and
    // made again by raise(), the tray icon or a notification. --hidden
    // starts without one.
    Q_PROPERTY(bool windowLoaded READ windowLoaded NOTIFY windowLoadedChanged)
    // the system's region as a two-letter code ("PL"), for local phone numbers
    Q_PROPERTY(QString territory READ territory CONSTANT)
    // the clipboard holds a picture (a screenshot): the composer pastes it as a file
    Q_PROPERTY(bool clipboardHasImage READ clipboardHasImage NOTIFY clipboardChanged)

public:
    explicit Desktop(QObject *parent = nullptr);
    ~Desktop() override;

    QWindow *window() const { return m_window; }
    void setWindow(QWindow *w);
    int unread() const { return m_unread; }
    void setUnread(int n);
    bool phone() const { return s_phone; }
    static bool isPhone() { return s_phone; }
    static void setPhone(bool on) { s_phone = on; }
#ifdef Q_OS_ANDROID
    bool trayAvailable() const { return false; }
#else
    bool trayAvailable() const { return m_tray != nullptr; }
#endif
    bool windowLoaded() const { return m_windowLoaded; }

    // a NotificationRow from the daemon; same id replaces the popup
    // (`service`: the network it came from, for its sound)
    Q_INVOKABLE void notify(const QVariantMap &row, const QString &service);
    Q_INVOKABLE void closeNotification(const QString &id);
    Q_INVOKABLE void raise();
    // Android may end what works in the background unless the user has allowed
    // it (elsewhere always allowed); askBackground() is the system's question
    Q_INVOKABLE bool backgroundAllowed() const;
    Q_INVOKABLE void askBackground() const;
    // the maker's name where the phone has a switch of its own for that, off
    // at first and not to be read: without it such a phone stops the app half
    // a minute after the screen goes dark (Oppo's ColorOS and its kin); else ""
    Q_INVOKABLE QString ownBackgroundSwitch() const;
    // the system's page about the app, the way there
    Q_INVOKABLE void openAppDetails() const;
    // the word a phone's keyboard still holds goes into the field it is typed
    // in, the cursor after it as it was
    Q_INVOKABLE void finishWord() const;

    Q_INVOKABLE QUrl fileUrl(const QString &path) const;
    // a local picture scaled once and cached (thumbnails.h); give the Image
    // a sourceSize
    Q_INVOKABLE QUrl thumbUrl(const QString &path) const;
    // how large a picture is as it is seen, from the head of its file; 0x0: none
    Q_INVOKABLE QSize pictureSize(const QString &path) const;
    // two message times on the same local day (the day separators)
    Q_INVOKABLE bool sameDay(double a, double b) const;
    // a message of one to three emoji and nothing else (shown large, no
    // bubble). In C++: QML's regular expressions have no \p{…} classes
    Q_INVOKABLE bool isJumbo(const QString &text) const;
    // up to two initials for an avatar: the first letter of the first two
    // words that have letters (a phone number gives none)
    Q_INVOKABLE QString initials(const QString &name) const;
    Q_INVOKABLE QString localPath(const QUrl &url) const;
    Q_INVOKABLE bool fileExists(const QString &path) const;
    Q_INVOKABLE void openFile(const QString &path) const;
    // a link somebody sent, where it is one that may be (openable.h)
    Q_INVOKABLE void openLink(const QString &link) const;
    Q_INVOKABLE void showInFolder(const QString &path) const;
    Q_INVOKABLE bool saveCopy(const QString &path, const QUrl &target) const;
    // a phone with WhatsApp on it too: its app there, or opened; the code to
    // log in with as a notification, seen in that app ("": taken away)
    Q_INVOKABLE bool whatsAppHere(bool open = false) const;
    Q_INVOKABLE void showLoginCode(const QString &title, const QString &body) const;
    // a phone's gallery and camera; filesPicked() follows
    Q_INVOKABLE bool pickMedia() const;
    // a phone's screen stays lit, while a film plays
    Q_INVOKABLE void keepLit(bool on) const;
    Q_INVOKABLE bool shoot(bool film) const;
    // a received picture or film among the phone's own, once for each message
    Q_INVOKABLE void keepInGallery(const QString &message, const QString &path);
    // files under their own names into a folder, or, on Android, into the
    // phone's gallery (`folder` is not asked then); on a thread of its own,
    // told by savedAll(). Nothing there is written over
    Q_INVOKABLE void saveAll(const QStringList &paths, const QUrl &folder);
    // where a save dialog starts: the folder last saved to, at first Downloads
    Q_INVOKABLE QUrl saveFolder() const;
    // a file of ours offered there under its own name
    Q_INVOKABLE QUrl saveTarget(const QString &path) const;
    Q_INVOKABLE void copyText(const QString &text) const;
    // a picture file's picture to the clipboard; false when it can't be read
    Q_INVOKABLE bool copyImage(const QString &path) const;
    Q_INVOKABLE QString mimeOf(const QString &path) const;
    // the icon of such files, one that is there
    Q_INVOKABLE QString mimeIcon(const QString &mime) const;
    Q_INVOKABLE QString formatSize(double bytes) const;
    Q_INVOKABLE double fileSize(const QString &path) const;
    Q_INVOKABLE QString formatDuration(double ms) const;
    Q_INVOKABLE QString formatTime(double ms) const;
    Q_INVOKABLE QString formatDay(double ms) const;
    QString territory() const;
    Q_INVOKABLE QString formatListTime(double ms) const;
    Q_INVOKABLE double now() const;
    // what's held right now (QML clicks don't carry it)
    Q_INVOKABLE int keyboardModifiers() const;
    // the files copied in a file manager (no folders); none when what is
    // copied is anything else
    Q_INVOKABLE QStringList clipboardFiles() const;
    // pasted image -> a temp file to send; "" if the clipboard has none
    Q_INVOKABLE QString clipboardImageToFile() const;
    bool clipboardHasImage() const;
    Q_INVOKABLE bool clipboardHasText() const;
    Q_INVOKABLE QString clipboardText() const;

Q_SIGNALS:
    void clipboardChanged();
    void savedAll(int saved, int failed);
    // `shot`: taken just now
    void filesPicked(const QStringList &paths, bool shot);
    void windowChanged();
    void windowLoadedChanged();
    // the window has just been let go: a moment to give memory back
    void windowUnloaded();
    void unreadChanged();
    void notificationActivated(const QString &chatId);
    void notificationReplied(const QString &chatId, const QString &messageId, const QString &text);
    void notificationClosedByUser(const QString &id);
    void quitRequested();

private:
    mutable QString m_saveFolder;
    QSet<QString> m_kept;
    bool m_keptRead = false;
    void updateTray();
    void setTrayToolTip(const QString &subTitle);
    void setWindowLoaded(bool on);
    void windowVisibilityChanged();

    static bool s_phone;
    QPointer<QWindow> m_window;
#ifdef Q_OS_WIN
    // Qt's own tray icon (KStatusNotifierItem falls back to it on Windows
    // anyway); notifications are its balloon messages, which Windows shows
    // as toasts. A click on one opens the chat of the newest
    QSystemTrayIcon *m_tray = nullptr;
    QMenu *m_trayMenu = nullptr;
    QString m_toastChat;
#elif !defined(Q_OS_ANDROID)
    KStatusNotifierItem *m_tray = nullptr;
#endif
    bool m_byName = true;   // tray icons by name (Plasma) or as pictures
    int m_unread = 0;
    bool m_windowLoaded = true;
    // raise() came while there was no window: done once it is there
    bool m_raisePending = false;
    QTimer m_unloadTimer;
#if !defined(Q_OS_WIN) && !defined(Q_OS_ANDROID)
    QHash<QString, QPointer<KNotification>> m_notes;
#endif
    QStringList m_noteOrder; // oldest first, to cap how many we keep alive
};
