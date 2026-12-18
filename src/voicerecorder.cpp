#include "tools.h"
#include "voicerecorder.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QAudioDevice>
#include <QMediaDevices>
#include <QMediaFormat>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace {

// Telegram's voice waveform: up to 100 samples of 5 bits, packed
// little-endian, from the peaks of the decoded audio (s16 mono)
QString packWaveform(const QByteArray &pcm)
{
    const auto *s = reinterpret_cast<const qint16 *>(pcm.constData());
    const qsizetype n = pcm.size() / 2;
    if (n <= 0)
        return {};
    const int bars = int(std::min<qsizetype>(100, n));
    QList<int> peaks(bars, 0);
    int top = 1;
    for (int i = 0; i < bars; ++i) {
        const qsizetype from = i * n / bars;
        const qsizetype to = std::max(from + 1, (i + 1) * n / bars);
        int p = 0;
        for (qsizetype j = from; j < to; ++j)
            p = std::max(p, std::abs(int(s[j])));
        peaks[i] = p;
        top = std::max(top, p);
    }
    QByteArray packed((bars * 5 + 7) / 8, '\0');
    for (int i = 0; i < bars; ++i) {
        const int v = std::clamp(peaks.at(i) * 31 / top, 0, 31);
        const int bit = i * 5;
        packed[bit / 8] = char(quint8(packed[bit / 8]) | quint8(v << (bit % 8)));
        if (bit % 8 > 3 && bit / 8 + 1 < packed.size())
            packed[bit / 8 + 1] = char(quint8(packed[bit / 8 + 1]) | quint8(v >> (8 - bit % 8)));
    }
    return QString::fromLatin1(packed.toBase64());
}

} // namespace

VoiceRecorder::VoiceRecorder(QObject *parent)
    : QObject(parent)
{
    m_session.setAudioInput(&m_input);
    m_session.setRecorder(&m_recorder);
    QMediaFormat format(QMediaFormat::Ogg);
    format.setAudioCodec(QMediaFormat::AudioCodec::Opus);
    m_recorder.setMediaFormat(format);
    m_recorder.setAudioChannelCount(1);
    m_recorder.setAudioSampleRate(48000);
    m_recorder.setAudioBitRate(32000);
    m_recorder.setEncodingMode(QMediaRecorder::ConstantBitRateEncoding);

    m_tick.setInterval(200);
    connect(&m_tick, &QTimer::timeout, this, &VoiceRecorder::durationChanged);
    connect(&m_recorder, &QMediaRecorder::recorderStateChanged, this, [this](QMediaRecorder::RecorderState s) {
        if (s == QMediaRecorder::StoppedState && m_recording) {
            m_duration = int(m_clock.elapsed());
            setRecording(false);
            if (m_cancelled)
                QFile::remove(m_path);
            else
                deliver();
        }
    });
    connect(&m_recorder, &QMediaRecorder::errorOccurred, this, [this](QMediaRecorder::Error, const QString &e) {
        setError(e);
        setRecording(false);
    });
}

VoiceRecorder::~VoiceRecorder()
{
    if (m_recording) {
        m_cancelled = true;
        m_recorder.stop();
    }
}

int VoiceRecorder::durationMs() const
{
    return m_recording ? int(m_clock.elapsed()) : m_duration;
}

void VoiceRecorder::start()
{
    if (m_recording)
        return;
    setError({});
    if (QMediaDevices::audioInputs().isEmpty()) {
        setError(tr("No microphone found"));
        return;
    }
    // the one the system uses now (it may have changed since)
    m_input.setDevice(QMediaDevices::defaultAudioInput());
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/voice"_s;
    QDir().mkpath(dir);
    m_path = dir + u"/voice-%1.ogg"_s.arg(QDateTime::currentMSecsSinceEpoch());
    m_recorder.setOutputLocation(QUrl::fromLocalFile(m_path));
    m_cancelled = false;
    m_clock.start();
    setRecording(true);
    m_recorder.record();
}

void VoiceRecorder::stop()
{
    if (m_recording)
        m_recorder.stop();
}

void VoiceRecorder::cancel()
{
    if (!m_recording)
        return;
    m_cancelled = true;
    m_recorder.stop();
}

void VoiceRecorder::setRecording(bool on)
{
    if (m_recording == on)
        return;
    m_recording = on;
    on ? m_tick.start() : m_tick.stop();
    Q_EMIT recordingChanged();
    Q_EMIT durationChanged();
}

void VoiceRecorder::setError(const QString &e)
{
    if (m_error == e)
        return;
    m_error = e;
    Q_EMIT errorChanged();
}

// the file is written: its waveform from ffmpeg (decoded to s16 mono at
// 8 kHz), then out; without ffmpeg it goes without one
void VoiceRecorder::deliver()
{
    const QString path = m_path;
    const int duration = m_duration;
    // the file the recorder chose (it may add an extension of its own)
    const QString actual = m_recorder.actualLocation().toLocalFile();
    const QString file = actual.isEmpty() ? path : actual;
    auto *ff = new QProcess(this);
    connect(ff, &QProcess::finished, this, [this, ff, file, duration] {
        const QString wave = ff->exitStatus() == QProcess::NormalExit && ff->exitCode() == 0
                                 ? packWaveform(ff->readAllStandardOutput())
                                 : QString();
        ff->deleteLater();
        Q_EMIT finished(file, duration, wave);
    });
    connect(ff, &QProcess::errorOccurred, this, [this, ff, file, duration](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        ff->deleteLater();
        Q_EMIT finished(file, duration, QString());
    });
    ff->start(findTool(u"ffmpeg"_s), {u"-v"_s, u"error"_s, u"-nostdin"_s, u"-i"_s, file, u"-ac"_s, u"1"_s,
                            u"-ar"_s, u"8000"_s, u"-f"_s, u"s16le"_s, u"-"_s});
}
