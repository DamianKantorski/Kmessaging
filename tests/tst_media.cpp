#include "media.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <clocale>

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

private Q_SLOTS:
    void initTestCase()
    {
        // as main() does: with a comma for the decimal point FFmpeg misreads
        // "min(1920,iw)"
        std::setlocale(LC_NUMERIC, "C");
        QVERIFY(m_tmp.isValid());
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
