#include "audiodevices.h"

#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QtEndian>

using namespace Qt::StringLiterals;

class TestAudioDevices : public QObject
{
    Q_OBJECT

    static QAudioFormat format(int channels, QAudioFormat::SampleFormat sample)
    {
        QAudioFormat f;
        f.setSampleRate(48000);
        f.setChannelCount(channels);
        f.setSampleFormat(sample);
        return f;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings(u"kmessaging"_s, u"settings"_s).remove(u"audio"_s);
    }

    // what a microphone gives, as 16-bit mono; a frame cut short is left out
    void mono()
    {
        const float stereo[] = {0.5f, 0.25f, -1.f, -1.f, 2.f, 2.f};
        const QByteArray out = AudioDevices::toMono(QByteArray(reinterpret_cast<const char *>(stereo), sizeof stereo) + "xy",
                                                    format(2, QAudioFormat::Float));
        QCOMPARE(out.size(), 6);
        QVERIFY(std::abs(qFromLittleEndian<qint16>(out.constData()) - 12287) <= 1);
        QCOMPARE(qFromLittleEndian<qint16>(out.constData() + 2), qint16(-32767));
        QCOMPARE(qFromLittleEndian<qint16>(out.constData() + 4), qint16(32767)); // held, not turned over
        QVERIFY(AudioDevices::toMono("abcd", QAudioFormat()).isEmpty());
    }

    void loudness()
    {
        const auto of = [](qint16 v) {
            QByteArray b(2, 0);
            qToLittleEndian(v, b.data());
            return AudioDevices::loudness(b);
        };
        QCOMPARE(AudioDevices::loudness({}), 0.0);
        QCOMPARE(of(0), 0.0);
        QCOMPARE(of(32767), 1.0);
        QCOMPARE(of(-32768), 1.0);
        QCOMPARE(of(1), 0.0);
        QVERIFY(std::abs(of(-3277) - 2.0 / 3) < 0.01); // -20 dB
    }

    void wav()
    {
        const QByteArray w = AudioDevices::wav("1234", 44100);
        QCOMPARE(w.size(), 48);
        QVERIFY(w.startsWith("RIFF") && w.endsWith("1234"));
        QCOMPARE(qFromLittleEndian<quint32>(w.constData() + 4), 40u);
        QCOMPARE(qFromLittleEndian<quint32>(w.constData() + 24), 44100u);
        QCOMPARE(qFromLittleEndian<quint32>(w.constData() + 40), 4u);
    }

    // kept, held between 0 and 1, and squared for the players
    void volume()
    {
        {
            AudioDevices d(nullptr);
            QCOMPARE(d.volume(), 1.0);
            QCOMPARE(d.inputGain(), 1.0);
            QSignalSpy said(&d, &AudioDevices::volumeChanged);
            d.setVolume(0.5);
            d.setVolume(0.5);
            d.setInputVolume(-3);
            QCOMPARE(said.count(), 2);
            QCOMPARE(d.gain(), 0.25);
        }
        AudioDevices again(nullptr);
        QCOMPARE(again.volume(), 0.5);
        QCOMPARE(again.inputVolume(), 0.0);
    }

    // a chosen device that is gone stays chosen, and the system's is used
    void gone()
    {
        {
            QSettings s(u"kmessaging"_s, u"settings"_s);
            s.setValue(u"audio/output"_s, u"none.such"_s);
            s.setValue(u"audio/outputName"_s, u"Headphones"_s);
        }
        AudioDevices d(nullptr);
        QCOMPARE(d.output(), u"none.such"_s);
        QCOMPARE(d.outputs().constFirst().toMap().value(u"id"_s).toString(), QString());
        const QVariantMap last = d.outputs().constLast().toMap();
        QCOMPARE(last.value(u"id"_s).toString(), u"none.such"_s);
        QVERIFY(last.value(u"name"_s).toString().contains(u"Headphones"_s));
        QCOMPARE(d.outputDevice(), QMediaDevices::defaultAudioOutput());
        d.setOutput({});
        QCOMPARE(QSettings(u"kmessaging"_s, u"settings"_s).value(u"audio/output"_s).toString(), QString());
    }
};

QTEST_GUILESS_MAIN(TestAudioDevices)
#include "tst_audiodevices.moc"
