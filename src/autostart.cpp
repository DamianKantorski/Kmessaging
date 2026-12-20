#include "autostart.h"

#include <QCoreApplication>
#ifndef Q_OS_WIN
#include <QDBusConnection>
#include <QDBusMessage>
#endif
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

const auto kAppId = QLatin1StringView(KMESSAGING_APPID);

// one argument of a desktop entry's Exec, quoted by the spec when needed
QString execArg(const QString &arg)
{
    static const QString special = u" \t\n\"'\\><~|&;$*?#()`"_s;
    if (std::none_of(arg.cbegin(), arg.cend(), [](QChar c) { return special.contains(c); }))
        return arg;
    QString q = arg;
    q.replace(u'\\', u"\\\\\\\\"_s); // backslash: escaped twice (string, then Exec)
    q.replace(u'"', u"\\\""_s);
    q.replace(u'`', u"\\`"_s);
    q.replace(u'$', u"\\$"_s);
    return u'"' + q + u'"';
}

// what starts this very program: the AppImage file rather than its mounted
// inside, else the binary
QString program()
{
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty())
        return appImage;
    const QString self = QCoreApplication::applicationFilePath();
    // installed in the PATH: the plain name survives an upgrade that moves it
    const QString inPath = QStandardPaths::findExecutable(QFileInfo(self).fileName());
    if (!inPath.isEmpty() && QFileInfo(inPath).canonicalFilePath() == QFileInfo(self).canonicalFilePath())
        return QFileInfo(self).fileName();
    return self;
}

} // namespace

namespace Autostart {

#ifdef Q_OS_WIN
// Windows: a value under the user's Run key, the program and --hidden
namespace {
QSettings &runKey()
{
    static QSettings s(u"HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"_s,
                       QSettings::NativeFormat);
    return s;
}
}

bool inFlatpak()
{
    return false;
}

QString entryPath()
{
    return runKey().fileName() + u"\\"_s + QStringLiteral(KMESSAGING_DISPLAY);
}

bool enabled()
{
    return runKey().contains(QStringLiteral(KMESSAGING_DISPLAY));
}

QString runValue()
{
    return u"\"%1\" --hidden"_s.arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
}

void refresh()
{
    // moved (the per-user install of 0.6 to Program Files): the entry follows
    if (enabled() && runKey().value(QStringLiteral(KMESSAGING_DISPLAY)).toString() != runValue())
        setEnabled(true);
}

bool setEnabled(bool on)
{
    QSettings &s = runKey();
    if (on)
        s.setValue(QStringLiteral(KMESSAGING_DISPLAY), runValue());
    else
        s.remove(QStringLiteral(KMESSAGING_DISPLAY));
    s.sync();
    return s.status() == QSettings::NoError;
}
#else
bool inFlatpak()
{
    return QFile::exists(u"/.flatpak-info"_s);
}

QString entryPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/autostart/"_s + kAppId
           + u".desktop"_s;
}

bool enabled()
{
    QFile f(entryPath());
    if (!f.open(QIODevice::ReadOnly))
        return false;
    // an entry switched off by the desktop's own settings
    const QByteArray text = f.readAll();
    return !text.contains("\nHidden=true") && !text.contains("X-GNOME-Autostart-enabled=false");
}

bool setEnabled(bool on)
{
    if (inFlatpak()) {
        // org.freedesktop.portal.Background: the portal writes the entry
        // (and may ask the user); its answer comes later, unread here
        QDBusMessage m = QDBusMessage::createMethodCall(u"org.freedesktop.portal.Desktop"_s,
                                                        u"/org/freedesktop/portal/desktop"_s,
                                                        u"org.freedesktop.portal.Background"_s,
                                                        u"RequestBackground"_s);
        QVariantMap options{
            {u"reason"_s, QCoreApplication::translate("Autostart", "Start with the desktop session, in the tray")},
            {u"autostart"_s, on},
            {u"commandline"_s, QStringList{QStringLiteral(KMESSAGING_EXE), u"--hidden"_s}},
            {u"dbus-activatable"_s, false},
        };
        m << QString() << options;
        return QDBusConnection::sessionBus().send(m);
    }

    const QString path = entryPath();
    if (!on) {
        return !QFile::exists(path) || QFile::remove(path);
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    const QString entry = u"[Desktop Entry]\n"
                          "Type=Application\n"
                          "Name=Kmessaging\n"
                          "Comment=WhatsApp and Telegram, started in the tray\n"
                          "Comment[pl]=WhatsApp i Telegram, uruchamiany w zasobniku\n"
                          "Exec=%1 --hidden\n"
                          "Icon=%2\n"
                          "Terminal=false\n"
                          "X-GNOME-Autostart-enabled=true\n"
                          "X-KDE-autostart-phase=2\n"_s.arg(execArg(program()), kAppId);
    f.write(entry.toUtf8());
    return f.commit();
}
#endif

} // namespace Autostart
