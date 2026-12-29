// What the app plays on and records from: the devices the user chose, or the
// system's own, followed as they change (headphones put in while something
// plays). Everything with sound asks here: Qt's players otherwise stay with the
// device that was the default one when they were made.
//
// Also how loud, and the tests of the Sound page: a sound on the chosen output, and a few
// seconds from the microphone, with their level, played back afterwards.
//
// Kept in settings.conf, [audio]. Made when first needed: Qt Multimedia is tens
// of MB.
#pragma once

#include <QAudioDevice>
#include <QAudioFormat>
#include <QBuffer>
#include <QMediaDevices>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariant>

#include <memory>

class QAudioOutput;
class QAudioSource;
class QMediaPlayer;

class AudioDevices : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // [{id, name}], the system's own first, with the id ""
    Q_PROPERTY(QVariantList outputs READ outputs NOTIFY changed)
    Q_PROPERTY(QVariantList inputs READ inputs NOTIFY changed)
    // the chosen ones' ids; one that isn't there now is kept, and the system's
    // used until it is back
    Q_PROPERTY(QString output READ output WRITE setOutput NOTIFY changed)
    Q_PROPERTY(QString input READ input WRITE setInput NOTIFY changed)
    // what to play on now
    Q_PROPERTY(QAudioDevice outputDevice READ outputDevice NOTIFY changed)

    // 0 to 1, as the sliders have them: of what is played (videos, voice
    // messages; the sound of a new message has its own) and of the microphone
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(double inputVolume READ inputVolume WRITE setInputVolume NOTIFY volumeChanged)
    // the same as Qt's players take it
    Q_PROPERTY(double gain READ gain NOTIFY volumeChanged)

    Q_PROPERTY(bool playing READ playing NOTIFY testChanged)
    Q_PROPERTY(bool listening READ listening NOTIFY testChanged)
    // 0 to 1, of the microphone's last moment
    Q_PROPERTY(double level READ level NOTIFY levelChanged)
    // how the test of the microphone ended: "", "ok", "silent" or "failed"
    Q_PROPERTY(QString result READ result NOTIFY testChanged)

public:
    // (no default parent, as in Sounds)
    explicit AudioDevices(QObject *parent);
    ~AudioDevices() override;
    static AudioDevices *instance();
    static AudioDevices *create(QQmlEngine *, QJSEngine *);

    QVariantList outputs() const;
    QVariantList inputs() const;
    QString output() const { return m_output.id; }
    QString input() const { return m_input.id; }
    void setOutput(const QString &id);
    void setInput(const QString &id);
    QAudioDevice outputDevice() const;
    QAudioDevice inputDevice() const;

    double volume() const { return m_volume; }
    double inputVolume() const { return m_inputVolume; }
    void setVolume(double v);
    void setInputVolume(double v);
    // squared: a slider's steps then sound about even
    double gain() const { return m_volume * m_volume; }
    double inputGain() const { return m_inputVolume * m_inputVolume; }

    bool playing() const { return m_playing; }
    bool listening() const { return m_source != nullptr; }
    double level() const { return m_level; }
    QString result() const { return m_result; }

    Q_INVOKABLE void testOutput();
    // some seconds at most; stopped sooner it is played back sooner
    Q_INVOKABLE void testInput();
    Q_INVOKABLE void stopInput();
    // the page is left: nothing listens or plays on
    Q_INVOKABLE void stopTests();

    // samples of any format as 16-bit mono
    static QByteArray toMono(const QByteArray &data, const QAudioFormat &format);
    static QByteArray wav(const QByteArray &mono, int rate);
    // the loudest of it as a meter shows it: 0 at -60 dB, 1 at full
    static double loudness(const QByteArray &mono);

Q_SIGNALS:
    void changed();
    void volumeChanged();
    void testChanged();
    void levelChanged();

private:
    struct Choice {
        QString id, name;
    };
    static QVariantList listOf(const QList<QAudioDevice> &devices, const QAudioDevice &standard, const Choice &chosen);
    static QAudioDevice find(const QList<QAudioDevice> &devices, const Choice &chosen, const QAudioDevice &standard);
    void choose(Choice &choice, const QString &id, const QList<QAudioDevice> &devices, const QString &key);
    void play();
    void read();
    void endInput(bool playBack);
    void setLevel(double level);

    QMediaDevices m_devices;
    Choice m_output, m_input;
    double m_volume = 1, m_inputVolume = 1;

    std::unique_ptr<QMediaPlayer> m_player;
    QAudioOutput *m_playerOutput = nullptr;
    QBuffer m_recorded;
    bool m_playing = false;

    std::unique_ptr<QAudioSource> m_source;
    QIODevice *m_stream = nullptr;
    QAudioFormat m_format;
    QByteArray m_heard;
    QTimer m_limit;
    double m_level = 0;
    QString m_result;
};
