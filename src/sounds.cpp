#include "sounds.h"

#include "audiodevices.h"

#include <QAudioOutput>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMediaPlayer>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#elif !defined(Q_OS_ANDROID)
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#endif

#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
struct Builtin {
    const char *id;
    const char *name;
};
// assets/sounds/<id>.ogg, made for this app (tools/make-sounds.py)
constexpr Builtin kBuiltin[] = {
    {"drop", QT_TRANSLATE_NOOP("Sounds", "Drop")},
    {"bell", QT_TRANSLATE_NOOP("Sounds", "Bell")},
    {"chord", QT_TRANSLATE_NOOP("Sounds", "Chord")},
    {"knock", QT_TRANSLATE_NOOP("Sounds", "Knock")},
    {"glass", QT_TRANSLATE_NOOP("Sounds", "Glass")},
    {"spark", QT_TRANSLATE_NOOP("Sounds", "Spark")},
};
const QString kDefault = u"builtin:drop"_s;
constexpr qint64 kMaxFile = 10 * 1024 * 1024;

QSettings store()
{
    return QSettings(u"kmessaging"_s, u"settings"_s);
}

QString folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/sounds"_s;
}
}

Sounds *Sounds::s_instance = nullptr;

Sounds *Sounds::create(QQmlEngine *, QJSEngine *)
{
    // main.cpp makes the one there is
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

Sounds::Sounds(QObject *parent)
    : QObject(parent)
{
    s_instance = this;
    QSettings s = store();
    s.beginGroup(u"sounds"_s);
    m_sound = s.value(u"default"_s, kDefault).toString();
    m_volume = std::clamp(s.value(u"volume"_s, 0.8).toDouble(), 0.0, 1.0);
    s.beginGroup(u"services"_s);
    const QStringList keys = s.childKeys();
    for (const QString &k : keys)
        m_services.insert(k, s.value(k).toString());

    m_release.setSingleShot(true);
    m_release.setInterval(20 * 1000);
    connect(&m_release, &QTimer::timeout, this, [this] {
        delete m_player;
        delete m_output;
        m_player = nullptr;
        m_output = nullptr;
    });
}

Sounds::~Sounds()
{
    delete m_player;   // before its output
    m_player = nullptr;
    s_instance = nullptr;
}

void Sounds::save() const
{
    QSettings s = store();
    s.beginGroup(u"sounds"_s);
    s.setValue(u"default"_s, m_sound);
    s.setValue(u"volume"_s, m_volume);
    s.remove(u"services"_s);
    s.beginGroup(u"services"_s);
    for (auto it = m_services.cbegin(); it != m_services.cend(); ++it)
        s.setValue(it.key(), it.value());
}

void Sounds::setSound(const QString &id)
{
    if (id.isEmpty() || m_sound == id)
        return;
    m_sound = id;
    save();
    Q_EMIT changed();
}

void Sounds::setVolume(double v)
{
    v = std::clamp(v, 0.0, 1.0);
    if (qFuzzyCompare(m_volume + 1, v + 1))
        return;
    m_volume = v;
    save();
    Q_EMIT changed();
}

QVariantMap Sounds::perService() const
{
    QVariantMap out;
    for (auto it = m_services.cbegin(); it != m_services.cend(); ++it)
        out.insert(it.key(), it.value());
    return out;
}

void Sounds::setServiceSound(const QString &service, const QString &id)
{
    if (service.isEmpty() || m_services.value(service) == id)
        return;
    if (id.isEmpty())
        m_services.remove(service);
    else
        m_services.insert(service, id);
    save();
    Q_EMIT changed();
}

QVariantList Sounds::choices() const
{
    QVariantList out;
    const auto add = [&out](const QString &id, const QString &name, bool removable = false) {
        out.append(QVariantMap{{u"id"_s, id}, {u"name"_s, name}, {u"removable"_s, removable}});
    };
    if (!m_skinSound.isEmpty())
        add(u"skin"_s, tr("The skin's sound"));
    for (const Builtin &b : kBuiltin)
        add(u"builtin:"_s + QLatin1String(b.id), tr(b.name));
    const QFileInfoList files = QDir(folder()).entryInfoList(QDir::Files, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &f : files)
        add(u"file:"_s + f.fileName(), f.completeBaseName(), true);
    add(u"system"_s, tr("The system's sound"));
    add(u"silent"_s, tr("No sound"));
    return out;
}

QString Sounds::addFile(const QString &path)
{
    const QFileInfo f(path);
    if (!f.isFile() || f.size() == 0 || f.size() > kMaxFile || !QDir().mkpath(folder()))
        return {};
    // the name goes into the list and the settings
    QString base = f.completeBaseName();
    base.replace(QRegularExpression(u"[^\\p{L}\\p{N} ._()-]+"_s), u"_"_s);
    base = base.left(60).trimmed();
    if (base.isEmpty() || base.startsWith(u'.'))
        base = u"sound"_s;
    const QString ext = f.suffix().toLower();
    QString name = base + u'.' + ext;
    for (int i = 2; QFile::exists(folder() + u'/' + name); ++i)
        name = base + u" (%1)."_s.arg(i) + ext;
    if (!QFile::copy(path, folder() + u'/' + name))
        return {};
    QFile::setPermissions(folder() + u'/' + name, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    Q_EMIT choicesChanged();
    return u"file:"_s + name;
}

void Sounds::removeFile(const QString &id)
{
    if (!id.startsWith(u"file:"_s))
        return;
    const QString path = source(id).toLocalFile();
    if (path.isEmpty())
        return;
    if (m_player)
        m_player->setSource(QUrl());   // Windows does not remove an open file
    QFile::remove(path);
    if (m_sound == id)
        m_sound = kDefault;
    m_services.removeIf([&id](const auto &it) { return it.value() == id; });
    save();
    Q_EMIT choicesChanged();
    Q_EMIT changed();
}

void Sounds::setSkinSound(const QString &path)
{
    if (m_skinSound == path)
        return;
    m_skinSound = path;
    Q_EMIT choicesChanged();
}

QUrl Sounds::source(const QString &id) const
{
    if (id.startsWith(u"builtin:"_s)) {
        const QString name = id.mid(8);
        for (const Builtin &b : kBuiltin)
            if (name == QLatin1String(b.id))
                return QUrl(u"qrc:/sounds/%1.ogg"_s.arg(name));
        return {};
    }
    if (id == u"skin"_s && !m_skinSound.isEmpty())
        return m_skinSound.startsWith(u":/"_s) ? QUrl(u"qrc"_s + m_skinSound) : QUrl::fromLocalFile(m_skinSound);
    if (id.startsWith(u"file:"_s)) {
        // a name only, never a way out of the folder
        const QString path = folder() + u'/' + QFileInfo(id.mid(5)).fileName();
        if (QFileInfo(path).isFile())
            return QUrl::fromLocalFile(path);
    }
    return {};
}

QString Sounds::effective(const QString &service) const
{
    QString id = m_services.value(service);
    if (id.isEmpty())
        id = m_sound;
    // a file or a skin that is gone
    if (id != u"system"_s && id != u"silent"_s && source(id).isEmpty())
        id = kDefault;
    return id;
}

bool Sounds::systemSound(const QString &service) const
{
    return effective(service) == u"system"_s;
}

void Sounds::play(const QString &service)
{
    const QUrl url = source(effective(service));
    if (url.isEmpty() || m_volume <= 0 || (m_last.isValid() && m_last.elapsed() < 1500))
        return;
    m_last.start();
#ifdef Q_OS_WIN
    // a full-screen game or film, a presentation, the first hour of Windows
    QUERY_USER_NOTIFICATION_STATE state;
    if (SUCCEEDED(SHQueryUserNotificationState(&state)) && state != QUNS_ACCEPTS_NOTIFICATIONS
        && state != QUNS_NOT_PRESENT && state != QUNS_APP)
        return;
    start(url);
#elif defined(Q_OS_ANDROID)
    start(url);
#else
    // "Do not disturb": the notification server says so (Plasma's does; one
    // that does not know the property answers with an error: play)
    QDBusMessage ask = QDBusMessage::createMethodCall(u"org.freedesktop.Notifications"_s,
                                                      u"/org/freedesktop/Notifications"_s,
                                                      u"org.freedesktop.DBus.Properties"_s, u"Get"_s);
    ask << u"org.freedesktop.Notifications"_s << u"Inhibited"_s;
    ask.setAutoStartService(false);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(ask, 800), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, url] {
        const QDBusPendingReply<QDBusVariant> reply = *w;
        w->deleteLater();
        if (!reply.isError() && reply.value().variant().toBool())
            return;
        start(url);
    });
#endif
}

void Sounds::preview(const QString &id)
{
    if (const QUrl url = source(id.isEmpty() ? m_sound : id); !url.isEmpty())
        start(url);
}

void Sounds::start(const QUrl &url)
{
    if (!m_player) {
        m_output = new QAudioOutput(this);
        m_player = new QMediaPlayer(this);
        m_player->setAudioOutput(m_output);
        connect(AudioDevices::instance(), &AudioDevices::changed, m_output,
                [out = m_output] { out->setDevice(AudioDevices::instance()->outputDevice()); });
        // let go some time after it has ended, however long it is
        connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState s) {
            if (s == QMediaPlayer::StoppedState)
                m_release.start();
        });
        connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString &text) {
            qWarning("notification sound: %s", qPrintable(text));
            m_release.start();
        });
    }
    m_output->setDevice(AudioDevices::instance()->outputDevice());
    // squared: the slider's steps then sound about even
    m_output->setVolume(float(m_volume * m_volume));
    m_player->stop();
    m_player->setSource(QUrl());   // the same one again starts over
    m_player->setSource(url);
    m_player->play();
    m_release.stop();
}
