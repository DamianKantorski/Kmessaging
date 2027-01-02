#include "media.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QtEndian>
#include <QTemporaryDir>
#include <QTest>

#include <clocale>
#include <atomic>
#include <cmath>
#include <thread>
#include <vector>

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

    static QByteArray read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    QString put(const QString &name, const QByteArray &data)
    {
        const QString path = m_tmp.filePath(name);
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() ? path : QString();
    }
    // a second of film, with sound or not
    QString film(const QByteArray &format, bool sound, const QByteArray &frameRate = "10:1")
    {
        const QString to = m_tmp.filePath(u"film-%1-%2"_s.arg(QString::fromLatin1(format)).arg(sound));
        media::Job job;
        job.input = put(u"in.y4m"_s, read(clip(64, 48)).replace("F10:1", "F" + frameRate));
        job.output = to;
        job.format = format;
        job.videoFilter = u"format=yuv420p"_s;
        job.videoEncoder = "mpeg4";
        QString error;
        if (!media::run(job, false, [](double) {}, &error)) {
            qWarning() << error;
            return {};
        }
        if (sound) {
            // (there is no muxing two files here: the sound in a file with no picture)
            job = {};
            job.input = m_tmp.filePath(u"tone.wav"_s);
            if (!writeTone(job.input))
                return {};
            job.output = to;
            job.format = format;
            job.noVideo = true;
            job.audio = media::Job::AacAudio;
            if (!media::run(job, false, [](double) {}, &error))
                return {};
        }
        return to;
    }
    // everything the app does with a file somebody sent; whatever it answers
    // (an empty error with a failure is no answer)
    void all(const QString &path)
    {
        (void)media::probe(path);
        QString error;
        if (media::stillOf(path, 200, &error).isNull())
            QVERIFY(!error.isEmpty());
        error.clear();
        (void)media::decodeAudio(path, 8000, &error);
        media::Job job;
        job.input = path;
        job.output = m_tmp.filePath(u"all.mp4"_s);
        job.format = "mp4";
        job.audio = media::Job::AacAudio;
        job.videoFilter = media::scaleIntoBox(1280, 720) + u",format=yuv420p"_s;
        job.videoEncoder = "mpeg4";
        error.clear();
        if (!media::run(job, false, [](double p) { QVERIFY(p >= 0 && p <= 1); }, &error))
            QVERIFY(!error.isEmpty());
        job.copyVideo = true;
        job.videoEncoder.clear();
        job.videoFilter.clear();
        error.clear();
        if (!media::run(job, false, [](double) {}, &error))
            QVERIFY(!error.isEmpty());
    }
    static int openFiles() { return int(QDir(u"/proc/self/fd"_s).entryList(QDir::Files | QDir::System).size()); }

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

    // the first bytes of a film or a picture, and then none of it
    void wrongHeaders_data()
    {
        QTest::addColumn<QByteArray>("head");
        QTest::newRow("nothing") << QByteArray();
        QTest::newRow("one byte") << QByteArray("\0", 1);
        QTest::newRow("mp4") << QByteArray("\0\0\0\x20" "ftypisom\0\0\2\0isomiso2avc1mp41", 32);
        QTest::newRow("mp4, a box of 4 GB") << QByteArray("\xff\xff\xff\xff" "ftypisom", 12);
        QTest::newRow("mp4, moov first") << QByteArray("\0\0\0\x10" "ftypisom\0\0\0\0\x7f\xff\xff\xff" "moov", 24);
        QTest::newRow("mkv") << QByteArray("\x1a\x45\xdf\xa3\x01\xff\xff\xff\xff\xff\xff\xff", 12);
        QTest::newRow("avi") << QByteArray("RIFF\xff\xff\xff\xff" "AVI LIST", 16);
        QTest::newRow("wav") << QByteArray("RIFF\xff\xff\xff\x7f" "WAVEfmt \xff\xff\xff\x7f", 20);
        QTest::newRow("ogg") << QByteArray("OggS\0\2\0\0\0\0\0\0\0\0", 14);
        QTest::newRow("flac") << QByteArray("fLaC\x80\xff\xff\xff", 8);
        QTest::newRow("gif") << QByteArray("GIF89a\xff\xff\xff\xff\xf7\0\0", 13);
        QTest::newRow("webp") << QByteArray("RIFF\xff\xff\xff\xffWEBPVP8X", 16);
    }
    void wrongHeaders()
    {
        QFETCH(QByteArray, head);
        all(put(u"head.mp4"_s, head));
        all(put(u"head.mp4"_s, head + QByteArray(5000, '\xa5')));
        QCOMPARE(media::stillOf(m_tmp.filePath(u"head.mp4"_s), 100), QImage());
    }

    // a sound whose header says half a billion samples a second, or one: an
    // error at once (the resampler took minutes over the first)
    void absurdRates()
    {
        QVERIFY(writeTone(m_tmp.filePath(u"rate.wav"_s)));
        const QByteArray whole = read(m_tmp.filePath(u"rate.wav"_s));
        for (const quint32 rate : {536878912u, 2147483647u, 1u}) {
            QByteArray b = whole;
            qToLittleEndian(rate, b.data() + 24);
            const QString path = put(u"rate2.wav"_s, b);
            QElapsedTimer t;
            t.start();
            QString error;
            QVERIFY(media::decodeAudio(path, 8000, &error).isEmpty());
            QVERIFY(!error.isEmpty());
            QVERIFY(!media::toOpus(path, m_tmp.filePath(u"rate.ogg"_s), &error));
            QVERIFY(!media::toAac(path, m_tmp.filePath(u"rate.aac"_s), &error));
            QVERIFY(t.elapsed() < 3000);
        }
    }

    // a download cut anywhere, a container with bytes changed: an answer each
    // time, and nothing read or written beside it (the sanitizers look)
    void damaged_data()
    {
        QTest::addColumn<QByteArray>("format");
        QTest::addColumn<bool>("sound");
        QTest::newRow("mp4") << QByteArray("mp4") << false;
        QTest::newRow("mkv") << QByteArray("matroska") << false;
        QTest::newRow("mp4, sound") << QByteArray("mp4") << true;
        QTest::newRow("mkv, sound") << QByteArray("matroska") << true;
        QTest::newRow("avi") << QByteArray("avi") << false;
    }
    void damaged()
    {
        QFETCH(QByteArray, format);
        QFETCH(bool, sound);
        const QString path = film(format, sound);
        QVERIFY(!path.isEmpty());
        const QByteArray whole = read(path);
        QVERIFY(media::probe(path).ok);
        for (int i = 0; i < 24; ++i)
            all(put(u"cut"_s, whole.left(whole.size() * i / 24)));
        quint32 r = 12345;
        const auto next = [&r](quint32 n) { return (r = r * 1664525 + 1013904223) / 7 % n; };
        for (int i = 0; i < 40; ++i) {
            QByteArray b = whole;
            for (int n = 0; n <= i % 6; ++n)
                b[next(quint32(b.size()))] = char(next(256));
            // (the boxes' sizes and the headers are at the start and the end)
            b[next(64)] = char(next(256));
            all(put(u"changed"_s, b));
        }
    }

    // only a picture, only sound: what is asked of the other one is an error,
    // and the film goes without
    void oneStreamOnly()
    {
        const QString silent = film("mp4", false);
        QVERIFY(media::probe(silent).audio.isEmpty());
        QVERIFY(!media::stillOf(silent, 100).isNull());
        QString error;
        QVERIFY(media::decodeAudio(silent, 8000, &error).isEmpty());
        QCOMPARE(error, u"no audio stream"_s);
        media::Job job;
        job.input = silent;
        job.output = m_tmp.filePath(u"out.mp4"_s);
        job.format = "mp4";
        job.copyVideo = true;
        job.audio = media::Job::AacAudio;
        QVERIFY2(media::run(job, false, [](double) {}, &error), qPrintable(error));
        QVERIFY(media::probe(job.output).audio.isEmpty());

        const QString sound = film("mp4", true);
        const media::Info i = media::probe(sound);
        QVERIFY(i.ok && i.video.isEmpty() && i.audio == u"aac"_s);
        QVERIFY(media::stillOf(sound, 100, &error).isNull());
        QCOMPARE(error, u"no video stream"_s);
        job.input = sound;
        QVERIFY(!media::run(job, false, [](double) {}, &error));
        QCOMPARE(error, u"no video stream"_s);
    }

    // a strip, a pillar, two pixels: still even sizes of at least two, and a still
    void oddShapes_data()
    {
        QTest::addColumn<QSize>("size");
        for (const QSize &s : {QSize(2, 2), QSize(4000, 2), QSize(2, 4000), QSize(16, 1600), QSize(3001, 31), QSize(321, 241), QSize(64, 4096)})
            QTest::addRow("%dx%d", s.width(), s.height()) << s;
    }
    void oddShapes()
    {
        QFETCH(QSize, size);
        media::Job job;
        job.input = clip(size.width(), size.height());
        job.output = m_tmp.filePath(u"odd.mp4"_s);
        job.format = "mp4";
        job.videoFilter = media::scaleIntoBox(1280, 720) + u",format=yuv420p"_s;
        job.videoEncoder = "mpeg4";
        QString error;
        QVERIFY2(media::run(job, false, [](double) {}, &error), qPrintable(error));
        const media::Info i = media::probe(job.output);
        QVERIFY(i.ok && i.width >= 2 && i.height >= 2 && i.width % 2 == 0 && i.height % 2 == 0);
        QVERIFY(std::max(i.width, i.height) <= 1280 && std::min(i.width, i.height) <= 720);
        QVERIFY(!media::stillOf(job.output, 300).isNull());
    }

    // a film of hours (a frame every ten minutes): its length, and progress
    // that goes up to the end and not beyond
    void veryLong()
    {
        const QString path = film("mp4", false, "1:600");
        QVERIFY(!path.isEmpty());
        QVERIFY(media::probe(path).duration > 2000);
        media::Job job;
        job.input = path;
        job.output = m_tmp.filePath(u"long.mp4"_s);
        job.format = "mp4";
        job.copyVideo = true;
        double last = 0;
        bool up = true;
        QString error;
        QVERIFY2(media::run(job, false, [&](double p) { up = up && p >= last && p <= 1; last = p; }, &error), qPrintable(error));
        QVERIFY(up);
        QCOMPARE(last, 1.0);
    }

    // a stream with no container around it says neither how long nor how large
    // it is: no division by that, and it can be sent
    void noMetadata()
    {
        const QString raw = film("m4v", false);
        QVERIFY(!raw.isEmpty());
        const media::Info i = media::probe(raw);
        QVERIFY(i.ok);
        QVERIFY(i.duration >= 0);
        QCOMPARE(i.width, 64);
        QVERIFY(!media::stillOf(raw, 100).isNull());
        all(raw);
    }

    // a "film" that is a list of other files: none of them is opened
    void listsOfFiles_data()
    {
        QTest::addColumn<QByteArray>("list");
        const QByteArray other = QFile::encodeName(m_tmp.filePath(u"other.ts"_s));
        QTest::newRow("hls") << "#EXTM3U\n#EXT-X-TARGETDURATION:10\n#EXTINF:1.0,\n" + other + "\n#EXT-X-ENDLIST\n";
        QTest::newRow("hls, beside it") << QByteArray("#EXTM3U\n#EXT-X-TARGETDURATION:10\n#EXTINF:1.0,\nother.ts\n#EXT-X-ENDLIST\n");
        QTest::newRow("concat") << QByteArray("ffconcat version 1.0\nfile other.ts\n");
    }
    void listsOfFiles()
    {
        QFETCH(QByteArray, list);
        QVERIFY(QFile::exists(m_tmp.filePath(u"other.ts"_s)) || QFile::copy(film("mpegts", false), m_tmp.filePath(u"other.ts"_s)));
        QVERIFY(!media::stillOf(m_tmp.filePath(u"other.ts"_s), 100).isNull());
        for (const char *name : {"list.mp4", "list.m3u8"}) {
            const QString path = put(QString::fromLatin1(name), list);
            QVERIFY(media::stillOf(path, 100).isNull());
            QVERIFY(media::probe(path).video.isEmpty());
        }
    }

    // after errors nothing stays open, and the next file works
    void letsGoAfterErrors()
    {
#ifndef Q_OS_LINUX
        QSKIP("counts /proc/self/fd");
#endif
        const QString good = film("mp4", false);
        const QByteArray whole = read(good);
        const QString cut = put(u"half.mp4"_s, whole.left(whole.size() / 2)), none = put(u"none.mp4"_s, {});
        all(cut);
        const int before = openFiles();
        for (int i = 0; i < 60; ++i) {
            all(i % 2 ? cut : none);
            media::Job job;
            job.input = good;
            job.output = u"/nowhere/x.mp4"_s;
            job.format = "mp4";
            job.copyVideo = true;
            QString error;
            QVERIFY(!media::run(job, false, [](double) {}, &error));
            job.output = m_tmp.filePath(u"x.mp4"_s);
            job.copyVideo = false;
            job.videoEncoder = "no such encoder";
            QVERIFY(!media::run(job, false, [](double) {}, &error));
            job.videoEncoder = "mpeg4";
            job.videoFilter = u"no such filter"_s;
            QVERIFY(!media::run(job, false, [](double) {}, &error));
        }
        QCOMPARE(openFiles(), before);
        QVERIFY(!media::stillOf(good, 100).isNull());
    }

    // several at once, good and bad, as a chat full of films asks for them
    void atOnce()
    {
        const QString good = film("mp4", false), bad = put(u"bad.mp4"_s, read(good).left(700));
        std::atomic<int> stills = 0, none = 0;
        std::vector<std::thread> threads;
        for (int t = 0; t < 8; ++t)
            threads.emplace_back([&, t] {
                for (int i = 0; i < 12; ++i) {
                    QString error;
                    if (media::stillOf((i + t) % 2 ? good : bad, 120, &error).isNull())
                        ++none;
                    else
                        ++stills;
                }
            });
        for (std::thread &t : threads)
            t.join();
        QCOMPARE(stills.load(), 48);
        QCOMPARE(none.load(), 48);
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
