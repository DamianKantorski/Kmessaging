// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

// The bars of a voice message (or an audio file), drawn the way Messenger
// draws them, whatever the protocol: the waveform the sender's app put in
// the message (WhatsApp, Telegram, Matrix's), or, where there is none
// (Messenger, Instagram, Session...), one worked out here from the file once
// it is downloaded (FFmpeg's libraries, on a worker thread, kept for the
// session).
class Waveforms : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // goes up whenever a file's waveform is ready, so bindings ask again
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    explicit Waveforms(QObject *parent = nullptr);

    int revision() const { return m_revision; }

    // count bar heights, 0.12..1 (the tallest bar 1): from wave (0..100 per
    // bar, any number of bars) if it has any, else from the file at path
    // (worked out the first time it is asked for: empty until then)
    Q_INVOKABLE QVariantList levels(const QVariantList &wave, const QString &path, int count);

    // 0..100 per bar, the peaks of 16-bit samples in count stretches
    static QList<int> peaks(const QByteArray &pcm16, int count);

Q_SIGNALS:
    void revisionChanged();

private:
    void compute(const QString &path);

    QHash<QString, QList<int>> m_files;
    QSet<QString> m_running;
    int m_revision = 0;
};
