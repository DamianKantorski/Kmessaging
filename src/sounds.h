// The sound of a new message: the app's own ones (assets/sounds), files the
// user adds, the skin's, the system's, or none; one for everything and, if
// wanted, another for a network. Played here, except the system's, which the
// notification itself asks for.
//
// A choice is an id: "system", "silent", "skin", "builtin:<name>" or
// "file:<name>" (in the data folder's sounds/). Kept in settings.conf, [sounds].
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QUrl>
#include <QVariant>

class QAudioOutput;
class QMediaPlayer;

class Sounds : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QString sound READ sound WRITE setSound NOTIFY changed)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY changed)
    // [{id, name, removable}] to choose from
    Q_PROPERTY(QVariantList choices READ choices NOTIFY choicesChanged)
    // the networks' own choices: {service: id}, those left out follow `sound`
    Q_PROPERTY(QVariantMap perService READ perService NOTIFY changed)

public:
    // (no default parent: QML would make one of its own with it, a second
    // one, instead of asking create())
    explicit Sounds(QObject *parent);
    ~Sounds() override;
    static Sounds *instance() { return s_instance; }
    static Sounds *create(QQmlEngine *, QJSEngine *);

    QString sound() const { return m_sound; }
    void setSound(const QString &id);
    double volume() const { return m_volume; }
    void setVolume(double v);
    QVariantList choices() const;
    QVariantMap perService() const;
    // "" goes back to following `sound`
    Q_INVOKABLE void setServiceSound(const QString &service, const QString &id);

    // a sound file of the user's, copied into the data folder; its id, or ""
    // when it can't be used (error() says why)
    Q_INVOKABLE QString addFile(const QString &path);
    Q_INVOKABLE void removeFile(const QString &id);
    Q_INVOKABLE void preview(const QString &id);

    // the active skin's sound file ("" for none); Skins sets it
    void setSkinSound(const QString &path);
    QString skinSound() const { return m_skinSound; }
    // the file behind an id (qrc: or local), "" for the system's and none
    QUrl source(const QString &id) const;

    // whether the notification should ask the system for its sound
    bool systemSound(const QString &service) const;
    // a new message on that network: its sound, unless the system is told not
    // to disturb. One for a burst of messages
    void play(const QString &service);

Q_SIGNALS:
    void changed();
    void choicesChanged();

private:
    QString effective(const QString &service) const;
    void start(const QUrl &url);
    void save() const;

    static Sounds *s_instance;
    QString m_sound;
    double m_volume = 0.8;
    QHash<QString, QString> m_services;
    QString m_skinSound;
    // made when first needed and let go a while after (the media backend is
    // tens of MB)
    QMediaPlayer *m_player = nullptr;
    QAudioOutput *m_output = nullptr;
    QTimer m_release;
    QElapsedTimer m_last;
};
