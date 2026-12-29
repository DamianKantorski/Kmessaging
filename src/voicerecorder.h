#pragma once

#include <QAudioInput>
#include <QElapsedTimer>
#include <QMediaCaptureSession>
#include <QMediaRecorder>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>

// A voice message from the microphone (AudioDevices): Opus in Ogg (what Telegram
// takes as a voice note), with its duration and the waveform the bubble
// draws (Telegram's: 5-bit samples, packed, base64). One per composer.
class VoiceRecorder : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(int durationMs READ durationMs NOTIFY durationChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit VoiceRecorder(QObject *parent = nullptr);
    ~VoiceRecorder() override;

    bool recording() const { return m_recording; }
    int durationMs() const;
    QString error() const { return m_error; }

    Q_INVOKABLE void start();
    // done: finished() with the file once it is written
    Q_INVOKABLE void stop();
    // dropped, nothing sent
    Q_INVOKABLE void cancel();

Q_SIGNALS:
    void recordingChanged();
    void durationChanged();
    void errorChanged();
    void finished(const QString &path, int durationMs, const QString &waveform);

private:
    void setRecording(bool on);
    void setError(const QString &e);
    void deliver();

    QMediaCaptureSession m_session;
    QAudioInput m_input;
    QMediaRecorder m_recorder;
    QTimer m_tick;
    QTimer m_errorGone;
    QElapsedTimer m_clock;
    QString m_path;
    QString m_error;
    bool m_recording = false;
    bool m_cancelled = false;
    int m_duration = 0;
};
