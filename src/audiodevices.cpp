#include "audiodevices.h"

#include <QAudioOutput>
#include <QAudioSource>
#include <QCoreApplication>
#include <QMediaPlayer>
#include <QSettings>
#include <QUrl>
#include <QtEndian>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
constexpr int kListenMs = 5000;
// quieter than this (about -55 dB) is no microphone but its noise
constexpr double kSilence = 0.08;

QSettings store()
{
    return QSettings(u"kmessaging"_s, u"settings"_s);
}
}

AudioDevices *AudioDevices::instance()
{
    static AudioDevices *one = new AudioDevices(qApp);
    return one;
}

AudioDevices *AudioDevices::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
    return instance();
}

AudioDevices::AudioDevices(QObject *parent)
    : QObject(parent)
{
    const QSettings s = store();
    m_output = {s.value(u"audio/output"_s).toString(), s.value(u"audio/outputName"_s).toString()};
    m_input = {s.value(u"audio/input"_s).toString(), s.value(u"audio/inputName"_s).toString()};
    m_volume = std::clamp(s.value(u"audio/volume"_s, 1.0).toDouble(), 0.0, 1.0);
    m_inputVolume = std::clamp(s.value(u"audio/inputVolume"_s, 1.0).toDouble(), 0.0, 1.0);
    // (also when only the system's default one becomes another)
    connect(&m_devices, &QMediaDevices::audioOutputsChanged, this, &AudioDevices::changed);
    connect(&m_devices, &QMediaDevices::audioInputsChanged, this, &AudioDevices::changed);
    m_limit.setSingleShot(true);
    m_limit.setInterval(kListenMs);
    connect(&m_limit, &QTimer::timeout, this, &AudioDevices::stopInput);
}

AudioDevices::~AudioDevices() = default;

QVariantList AudioDevices::listOf(const QList<QAudioDevice> &devices, const QAudioDevice &standard, const Choice &chosen)
{
    QVariantList list{QVariantMap{{u"id"_s, QString()},
                                  {u"name"_s, standard.isNull() ? tr("The system's default")
                                                                : tr("The system's default (%1)").arg(standard.description())}}};
    bool there = chosen.id.isEmpty();
    for (const QAudioDevice &d : devices) {
        const QString id = QString::fromUtf8(d.id());
        there |= id == chosen.id;
        list << QVariantMap{{u"id"_s, id}, {u"name"_s, d.description()}};
    }
    if (!there)
        list << QVariantMap{{u"id"_s, chosen.id}, {u"name"_s, tr("%1 (not connected)").arg(chosen.name)}};
    return list;
}

QAudioDevice AudioDevices::find(const QList<QAudioDevice> &devices, const Choice &chosen, const QAudioDevice &standard)
{
    if (!chosen.id.isEmpty())
        for (const QAudioDevice &d : devices)
            if (QString::fromUtf8(d.id()) == chosen.id)
                return d;
    return !standard.isNull() || devices.isEmpty() ? standard : devices.constFirst();
}

QVariantList AudioDevices::outputs() const
{
    return listOf(QMediaDevices::audioOutputs(), QMediaDevices::defaultAudioOutput(), m_output);
}

QVariantList AudioDevices::inputs() const
{
    return listOf(QMediaDevices::audioInputs(), QMediaDevices::defaultAudioInput(), m_input);
}

QAudioDevice AudioDevices::outputDevice() const
{
    return find(QMediaDevices::audioOutputs(), m_output, QMediaDevices::defaultAudioOutput());
}

QAudioDevice AudioDevices::inputDevice() const
{
    return find(QMediaDevices::audioInputs(), m_input, QMediaDevices::defaultAudioInput());
}

void AudioDevices::choose(Choice &choice, const QString &id, const QList<QAudioDevice> &devices, const QString &key)
{
    if (choice.id == id)
        return;
    choice = {id, {}};
    for (const QAudioDevice &d : devices)
        if (QString::fromUtf8(d.id()) == id)
            choice.name = d.description();
    QSettings s = store();
    s.setValue(u"audio/"_s + key, choice.id);
    s.setValue(u"audio/"_s + key + u"Name"_s, choice.name);
    Q_EMIT changed();
}

void AudioDevices::setOutput(const QString &id)
{
    choose(m_output, id, QMediaDevices::audioOutputs(), u"output"_s);
}

void AudioDevices::setInput(const QString &id)
{
    if (listening() && id != m_input.id)
        endInput(false);
    choose(m_input, id, QMediaDevices::audioInputs(), u"input"_s);
}

void AudioDevices::setVolume(double v)
{
    v = std::clamp(v, 0.0, 1.0);
    if (m_volume == v)
        return;
    m_volume = v;
    store().setValue(u"audio/volume"_s, v);
    if (m_player)
        m_playerOutput->setVolume(float(gain()));
    Q_EMIT volumeChanged();
}

void AudioDevices::setInputVolume(double v)
{
    v = std::clamp(v, 0.0, 1.0);
    if (m_inputVolume == v)
        return;
    m_inputVolume = v;
    store().setValue(u"audio/inputVolume"_s, v);
    if (m_source)
        m_source->setVolume(inputGain());
    Q_EMIT volumeChanged();
}

// ------------------------------------------------------------------- tests

void AudioDevices::play()
{
    if (!m_player) {
        m_player = std::make_unique<QMediaPlayer>();
        m_playerOutput = new QAudioOutput(m_player.get());
        m_player->setAudioOutput(m_playerOutput);
        connect(this, &AudioDevices::changed, m_playerOutput, [this] { m_playerOutput->setDevice(outputDevice()); });
        connect(m_player.get(), &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState s) {
            m_playing = s == QMediaPlayer::PlayingState;
            Q_EMIT testChanged();
        });
    }
    m_playerOutput->setDevice(outputDevice());
    m_playerOutput->setVolume(float(gain()));
}

void AudioDevices::testOutput()
{
    if (listening())
        endInput(false);
    play();
    m_player->setSource(QUrl());
    m_player->setSource(QUrl(u"qrc:/sounds/chord.ogg"_s));
    m_player->play();
}

void AudioDevices::testInput()
{
    if (listening())
        return;
    if (m_player)
        m_player->stop();
    m_heard.clear();
    m_result.clear();
    const QAudioDevice device = inputDevice();
    m_format = device.preferredFormat();
    if (device.isNull() || !m_format.isValid()) {
        m_result = u"failed"_s;
        Q_EMIT testChanged();
        return;
    }
    m_source = std::make_unique<QAudioSource>(device, m_format);
    m_source->setVolume(inputGain());
    m_stream = m_source->start();
    if (!m_stream || m_source->error() != QAudio::NoError) {
        m_source.reset();
        m_stream = nullptr;
        m_result = u"failed"_s;
        Q_EMIT testChanged();
        return;
    }
    connect(m_stream, &QIODevice::readyRead, this, &AudioDevices::read);
    m_limit.start();
    Q_EMIT testChanged();
}

void AudioDevices::read()
{
    if (!m_stream)
        return;
    const QByteArray piece = toMono(m_stream->readAll(), m_format);
    if (piece.isEmpty())
        return;
    m_heard += piece;
    // up at once, down slowly, as meters do
    setLevel(std::max(loudness(piece), m_level * 0.85));
}

void AudioDevices::stopInput()
{
    if (listening())
        endInput(true);
}

void AudioDevices::stopTests()
{
    if (listening())
        endInput(false);
    if (m_player) {
        m_player.reset();
        m_playerOutput = nullptr;
        m_playing = false;
    }
    m_recorded.close();
    m_result.clear();
    Q_EMIT testChanged();
}

void AudioDevices::endInput(bool playBack)
{
    m_limit.stop();
    if (playBack)
        read();
    m_source->stop();
    // (its stream goes with it, and it may be what called us)
    m_source.release()->deleteLater();
    m_stream = nullptr;
    setLevel(0);
    if (playBack) {
        m_result = m_heard.isEmpty() || loudness(m_heard) < kSilence ? u"silent"_s : u"ok"_s;
        if (m_result == u"ok"_s) {
            play();
            m_player->setSource(QUrl());
            m_recorded.close();
            m_recorded.setData(wav(m_heard, m_format.sampleRate()));
            m_recorded.open(QIODevice::ReadOnly);
            m_player->setSourceDevice(&m_recorded, QUrl(u"test.wav"_s));
            m_player->play();
        }
    }
    m_heard.clear();
    Q_EMIT testChanged();
}

void AudioDevices::setLevel(double level)
{
    if (m_level == level)
        return;
    m_level = level;
    Q_EMIT levelChanged();
}

QByteArray AudioDevices::toMono(const QByteArray &data, const QAudioFormat &format)
{
    const int channels = format.channelCount(), sample = format.bytesPerSample();
    if (channels <= 0 || sample <= 0)
        return {};
    const qsizetype frames = data.size() / (channels * sample);
    QByteArray out(frames * 2, Qt::Uninitialized);
    const char *in = data.constData();
    for (qsizetype i = 0; i < frames; ++i) {
        float sum = 0;
        for (int c = 0; c < channels; ++c, in += sample)
            sum += format.normalizedSampleValue(in);
        qToLittleEndian(qint16(std::clamp(sum / float(channels), -1.f, 1.f) * 32767), out.data() + i * 2);
    }
    return out;
}

QByteArray AudioDevices::wav(const QByteArray &mono, int rate)
{
    QByteArray h(44, 0);
    char *p = h.data();
    memcpy(p, "RIFF", 4);
    qToLittleEndian(quint32(36 + mono.size()), p + 4);
    memcpy(p + 8, "WAVEfmt ", 8);
    qToLittleEndian(quint32(16), p + 16);
    qToLittleEndian(quint16(1), p + 20); // PCM
    qToLittleEndian(quint16(1), p + 22); // mono
    qToLittleEndian(quint32(rate), p + 24);
    qToLittleEndian(quint32(rate * 2), p + 28);
    qToLittleEndian(quint16(2), p + 32);
    qToLittleEndian(quint16(16), p + 34);
    memcpy(p + 36, "data", 4);
    qToLittleEndian(quint32(mono.size()), p + 40);
    return h + mono;
}

double AudioDevices::loudness(const QByteArray &mono)
{
    int top = 0;
    for (qsizetype i = 0; i + 1 < mono.size(); i += 2)
        top = std::max(top, std::abs(int(qFromLittleEndian<qint16>(mono.constData() + i))));
    return top == 0 ? 0 : std::clamp(1 + 20 * std::log10(top / 32767.0) / 60, 0.0, 1.0);
}
