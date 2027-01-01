#include "media.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <clocale>
#include <cmath>

using namespace Qt::StringLiterals;

class TestMedia : public QObject
{
    Q_OBJECT

    QTemporaryDir m_tmp;

    // a grey clip: YUV4MPEG2, frames as they are
    QString clip(int w, int h)
    {
        const QString path = m_tmp.filePath(u"%1x%2.y4m"_s.arg(w).arg(h));
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return {};
        f.write("YUV4MPEG2 W" + QByteArray::number(w) + " H" + QByteArray::number(h) + " F10:1 Ip A1:1 C420jpeg\n");
        const qsizetype chroma = qsizetype((w + 1) / 2) * ((h + 1) / 2);
        const QByteArray frame(qsizetype(w) * h + 2 * chroma, char(0x80));
        for (int i = 0; i < 5; ++i)
            f.write("FRAME\n" + frame);
        return path;
    }

    // a second of a tone, 48 kHz mono, as a WAV file
    static bool writeTone(const QString &path)
    {
        const int n = 48000;
        QByteArray pcm(n * 2, '\0');
        for (int i = 0; i < n; ++i)
            reinterpret_cast<qint16 *>(pcm.data())[i] = qint16(8000 * std::sin(i * 440 * 2 * M_PI / n));
        const auto le = [](quint32 v, int bytes) {
            QByteArray b;
            for (int i = 0; i < bytes; ++i)
                b.append(char(v >> (8 * i)));
            return b;
        };
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        f.write("RIFF" + le(36 + pcm.size(), 4) + "WAVEfmt " + le(16, 4) + le(1, 2) + le(1, 2) + le(n, 4) + le(n * 2, 4)
                + le(2, 2) + le(16, 2) + "data" + le(pcm.size(), 4) + pcm);
        return true;
    }

private Q_SLOTS:
    void initTestCase()
    {
        // as main() does: with a comma for the decimal point FFmpeg misreads
        // "min(1920,iw)"
        std::setlocale(LC_NUMERIC, "C");
        QVERIFY(m_tmp.isValid());
    }

    // a still for the bubble: scaled down, and not the dark it fades in from
    void still()
    {
        const QImage small = media::stillOf(clip(640, 360), 960);
        QCOMPARE(small.size(), QSize(640, 360));
        QCOMPARE(media::stillOf(clip(1080, 1920), 960).size(), QSize(540, 960));

        const QString path = m_tmp.filePath(u"fade.y4m"_s);
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("YUV4MPEG2 W64 H64 F10:1 Ip A1:1 C420jpeg\n");
        for (int i = 0; i < 20; ++i)
            f.write("FRAME\n" + QByteArray(64 * 64, char(i < 10 ? 0 : 200)) + QByteArray(2 * 32 * 32, char(0x80)));
        f.close();
        const QImage lit = media::stillOf(path, 960);
        QVERIFY(qGray(lit.pixel(32, 32)) > 150);

        QString error;
        QFile junk(m_tmp.filePath(u"junk.mp4"_s));
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.write("not a video");
        junk.close();
        QVERIFY(media::stillOf(junk.fileName(), 960, &error).isNull());
        QVERIFY(!error.isEmpty());
    }

    void scaleIntoBox_data()
    {
        QTest::addColumn<QSize>("from");
        QTest::addColumn<QSize>("to");
        QTest::newRow("wide") << QSize(1920, 1080) << QSize(1280, 720);
        QTest::newRow("upright") << QSize(1080, 1920) << QSize(720, 1280);
        QTest::newRow("square") << QSize(1000, 1000) << QSize(720, 720);
        QTest::newRow("small stays") << QSize(640, 360) << QSize(640, 360);
    }
    void scaleIntoBox()
    {
        QFETCH(QSize, from);
        QFETCH(QSize, to);
        media::Job job;
        job.input = clip(from.width(), from.height());
        job.output = m_tmp.filePath(u"out.mp4"_s);
        job.format = "mp4";
        job.videoFilter = media::scaleIntoBox(1280, 720) + u",format=yuv420p"_s;
        job.videoEncoder = "mpeg4"; // in every FFmpeg build, unlike x264
        QString error;
        double last = 0;
        QVERIFY2(media::run(job, false, [&](double p) { last = p; }, &error), qPrintable(error));
        const media::Info out = media::probe(job.output);
        QVERIFY(out.ok);
        QCOMPARE(QSize(out.width, out.height), to);
        QCOMPARE(out.video, u"mpeg4"_s);
        QVERIFY(last <= 1);
    }

    // a file the network takes: the rate its length leaves, and a picture that
    // still looks well at it
    void fitInto()
    {
        // 33 s into Instagram's 25 MB: full size
        const media::Fit some = media::fitInto(25'000'000, 33.1, 192000);
        QVERIFY(some.bitrate > 5'000'000 && some.bitrate < 6'000'000);
        QCOMPARE(some.shortSide, 1080);
        // whatever its length, all of it is less than the limit
        for (const double seconds : {1.0, 60.0, 120.0, 200.0, 280.0}) {
            const media::Fit f = media::fitInto(25'000'000, seconds, 192000);
            QVERIFY(f.bitrate > 0);
            QVERIFY((f.bitrate + 192000.0) * seconds / 8 < 25'000'000);
        }
        QCOMPARE(media::fitInto(25'000'000, 120, 192000).shortSide, 720);
        QCOMPARE(media::fitInto(25'000'000, 300, 128000).shortSide, 480);
        // SD is the least: ten minutes do not fit, nor does an hour, and what is not known is no limit to go by
        QCOMPARE(media::fitInto(25'000'000, 600, 128000).bitrate, 0);
        QCOMPARE(media::fitInto(25'000'000, 3600, 128000).bitrate, 0);
        QCOMPARE(media::fitInto(0, 10, 0).bitrate, 0);
        QCOMPARE(media::fitInto(25'000'000, 0, 0).bitrate, 0);
    }

    void cancelled()
    {
        media::Job job;
        job.input = clip(640, 360);
        job.output = m_tmp.filePath(u"cancelled.mp4"_s);
        job.format = "mp4";
        job.videoEncoder = "mpeg4";
        QString error;
        QVERIFY(!media::run(job, true, [](double) {}, &error));
        QCOMPARE(error, u"cancelled"_s);
    }

    void silence()
    {
        const auto samples = [](int n, auto at) {
            QByteArray b(n * 2, '\0');
            for (int i = 0; i < n; ++i)
                reinterpret_cast<qint16 *>(b.data())[i] = qint16(at(i));
            return b;
        };
        QVERIFY(media::isSilent({}));
        QVERIFY(media::isSilent(samples(8000, [](int) { return 0; })));
        // a stray last bit
        QVERIFY(media::isSilent(samples(8000, [](int i) { return i % 1000 ? 0 : -1; })));
        // the faintest noise is a microphone's
        QVERIFY(!media::isSilent(samples(8000, [](int i) { return i % 5 ? 0 : 1; })));
        // a word in a long silence
        QVERIFY(!media::isSilent(samples(80000, [](int i) { return i > 79000 ? 300 : 0; })));
    }

    void toAac()
    {
        const QString from = m_tmp.filePath(u"voice.wav"_s), to = m_tmp.filePath(u"voice.aac"_s);
        QVERIFY(writeTone(from));

        QString error;
        QVERIFY2(media::toAac(from, to, &error), qPrintable(error));
        QFile out(to);
        QVERIFY(out.open(QIODevice::ReadOnly));
        const QByteArray head = out.read(2);
        QCOMPARE(quint8(head[0]), quint8(0xff)); // ADTS: a sync word at each frame
        QCOMPARE(quint8(head[1]) & 0xf0, 0xf0);
        const media::Info info = media::probe(to);
        QVERIFY(info.ok);
        QCOMPARE(info.audio, u"aac"_s);
        QVERIFY(info.video.isEmpty());
        const QByteArray back = media::decodeAudio(to, 8000);
        QVERIFY(qAbs(back.size() / 2 - 8000) < 1200);
        QVERIFY(!media::isSilent(back));

        QVERIFY(!media::toAac(clip(64, 64), m_tmp.filePath(u"none.aac"_s), &error));
        QCOMPARE(error, u"no audio stream"_s);
    }

    // (Android's recorder writes FLAC)
    void toOpus()
    {
        if (!media::hasEncoder("libopus"))
            QSKIP("no libopus in this FFmpeg");
        const QString from = m_tmp.filePath(u"voice.wav"_s), to = m_tmp.filePath(u"voice.ogg"_s);
        QVERIFY(writeTone(from));
        QString error;
        QVERIFY2(media::toOpus(from, to, &error), qPrintable(error));
        const media::Info i = media::probe(to);
        QCOMPARE(i.audio, u"opus"_s);
        QCOMPARE(i.format, u"ogg"_s);
        QVERIFY(std::abs(i.duration - media::probe(from).duration) < 0.1);
        QVERIFY(!media::isSilent(media::decodeAudio(to, 8000)));
    }

    void notMedia()
    {
        QFile f(m_tmp.filePath(u"text.mp4"_s));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not a video");
        f.close();
        QVERIFY(!media::probe(f.fileName()).ok);
        QVERIFY(!media::probe(m_tmp.filePath(u"missing"_s)).ok);
    }
};

QTEST_GUILESS_MAIN(TestMedia)
#include "tst_media.moc"
