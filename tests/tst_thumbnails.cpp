// The pictures' provider (src/thumbnails.cpp), asked as Qt Quick asks it: from
// a thread of its own, which lets go of an answer as soon as it is told that
// it is there. Until 0.11.0 the decoding thread could still be telling then,
// and the app ended now and then while a chat with photos was scrolled.
#include "thumbnails.h"

#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <atomic>
#include <memory>
#include <vector>

using namespace Qt::StringLiterals;

class TestThumbnails : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

    void picture()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("a b%.png"));
        QImage img(400, 200, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(file));
        ThumbnailProvider p;
        const QString id = ThumbnailProvider::urlFor(file).toString(QUrl::FullyEncoded).mid(int(qstrlen("image://thumb/")));
        std::unique_ptr<QQuickImageResponse> r(p.requestImageResponse(id, QSize(100, 0)));
        bool told = false;
        connect(r.get(), &QQuickImageResponse::finished, this, [&] { told = true; });
        QTRY_VERIFY(told);
        QVERIFY2(r->errorString().isEmpty(), qPrintable(r->errorString()));
        std::unique_ptr<QQuickTextureFactory> t(r->textureFactory());
        QCOMPARE(t->image().size(), QSize(100, 50));

        std::unique_ptr<QQuickImageResponse> none(p.requestImageResponse(QStringLiteral("/nowhere.jpg"), {}));
        told = false;
        connect(none.get(), &QQuickImageResponse::finished, this, [&] { told = true; });
        QTRY_VERIFY(told);
        QVERIFY(!none->errorString().isEmpty());
    }

    // one picture, as it was asked for: its size, or why there is none
    static QSize sizeOf(ThumbnailProvider &p, const QString &file, const QSize &asked, QString *error = nullptr)
    {
        const QString id = ThumbnailProvider::urlFor(file).toString(QUrl::FullyEncoded).mid(int(qstrlen("image://thumb/")));
        std::unique_ptr<QQuickImageResponse> r(p.requestImageResponse(id, asked));
        QSignalSpy told(r.get(), &QQuickImageResponse::finished);
        if (!told.wait(20000))
            return {-9, -9};
        if (error)
            *error = r->errorString();
        if (!r->errorString().isEmpty())
            return {};
        std::unique_ptr<QQuickTextureFactory> t(r->textureFactory());
        return t ? t->textureSize() : QSize();
    }

    void damagedOnes()
    {
        QTemporaryDir dir;
        ThumbnailProvider p;
        QImage img(300, 200, QImage::Format_RGB32);
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 300; ++x)
                img.setPixel(x, y, qRgb(x, y, x ^ y));
        for (const char *format : {"png", "jpg"}) {
            const QString whole = dir.filePath(u"whole."_s + QString::fromLatin1(format));
            QVERIFY(img.save(whole));
            QFile in(whole);
            QVERIFY(in.open(QIODevice::ReadOnly));
            const QByteArray data = in.readAll();
            for (int i = 0; i < 12; ++i) {
                QFile out(dir.filePath(u"%1-%2.%3"_s.arg(i).arg(i % 3).arg(QString::fromLatin1(format))));
                QVERIFY(out.open(QIODevice::WriteOnly));
                QByteArray b = data.left(data.size() * i / 12);
                if (i % 3 == 1 && b.size() > 40)
                    b[20] = '\x7f'; // (a PNG of 2 billion pixels a row, among others)
                out.write(b);
                out.close();
                QString error;
                const QSize s = sizeOf(p, out.fileName(), QSize(100, 0), &error);
                QVERIFY(s != QSize(-9, -9));
                // half of a picture may be shown, but never as another size
                QVERIFY(!error.isEmpty() || i % 3 == 1 || s == QSize(100, 67));
                if (i == 0)
                    QVERIFY(!error.isEmpty());
            }
        }
        // a whole one goes on working after them
        QCOMPARE(sizeOf(p, dir.filePath(u"whole.png"_s), QSize(150, 0)), QSize(150, 100));
    }

    void oddShapes()
    {
        QTemporaryDir dir;
        ThumbnailProvider p;
        const auto make = [&](int w, int h) {
            const QString f = dir.filePath(u"%1x%2.png"_s.arg(w).arg(h));
            QImage i(w, h, QImage::Format_ARGB32);
            i.fill(Qt::transparent);
            return i.save(f) ? f : QString();
        };
        QCOMPARE(sizeOf(p, make(1, 5000), QSize(600, 300)), QSize(1, 5000)); // never made larger
        QCOMPARE(sizeOf(p, make(5000, 1), QSize(0, 0)), QSize(5000, 1));
        QCOMPARE(sizeOf(p, make(5000, 2), QSize(100, 0)), QSize(100, 1)); // never nothing
        QCOMPARE(sizeOf(p, make(1, 1), QSize(100, 100)), QSize(1, 1));
    }

    // the copy kept on disk was cut (the app killed, a full disk): made anew
    void damagedCopy()
    {
        QTemporaryDir dir;
        QImage img(900, 600, QImage::Format_RGB32);
        img.fill(Qt::blue);
        const QString file = dir.filePath(u"x.png"_s);
        QVERIFY(img.save(file));
        QDir copies(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/thumbs"_s);
        copies.removeRecursively();
        {
            ThumbnailProvider p;
            QCOMPARE(sizeOf(p, file, QSize(91, 0)), QSize(91, 61));
        }
        const QStringList kept = copies.entryList(QDir::Files);
        QCOMPARE(kept.size(), 1);
        QVERIFY(QFile::resize(copies.filePath(kept[0]), 20));
        // (out of memory too: other pictures in its place)
        ThumbnailProvider p;
        for (int i = 0; i < 12; ++i)
            (void)sizeOf(p, file, QSize(800 + i, 0));
        QCOMPARE(sizeOf(p, file, QSize(91, 0)), QSize(91, 61));
    }

    // a chat scrolled quickly: many at once, half of them let go of meanwhile
    void manyAtOnce()
    {
        QTemporaryDir dir;
        QStringList files;
        for (int i = 0; i < 12; ++i) {
            QImage img(400 + i, 300, QImage::Format_RGB32);
            img.fill(QColor::fromHsv(i * 20, 200, 200));
            files << dir.filePath(u"%1.png"_s.arg(i));
            QVERIFY(img.save(files.last()));
        }
        files << dir.filePath(u"missing.png"_s);
        ThumbnailProvider p;
        int told = 0, bad = 0;
        std::vector<std::unique_ptr<QQuickImageResponse>> kept;
        for (int i = 0; i < 600; ++i) {
            const QString file = files[i % files.size()];
            const QString id = ThumbnailProvider::urlFor(file).toString(QUrl::FullyEncoded).mid(int(qstrlen("image://thumb/")));
            auto r = std::unique_ptr<QQuickImageResponse>(p.requestImageResponse(id, QSize(50 + i % 5, 0)));
            if (i % 2) {
                connect(r.get(), &QQuickImageResponse::finished, this, [&, which = r.get()] {
                    ++told;
                    bad += !which->errorString().isEmpty();
                });
                kept.push_back(std::move(r));
            } // (else gone at once, its work perhaps begun)
            if (i % 50 == 0)
                QCoreApplication::processEvents();
        }
        QTRY_COMPARE_WITH_TIMEOUT(told, int(kept.size()), 20000);
        int missing = 0;
        for (int i = 1; i < 600; i += 2)
            missing += i % files.size() == files.size() - 1;
        QCOMPARE(bad, missing);
    }

    // let go of when told, and before
    void letGo()
    {
        ThumbnailProvider p;
        QThread reader;
        QObject there;
        there.moveToThread(&reader);
        reader.start();
        std::atomic<int> told = 0;
        constexpr int kMany = 60000;
        QMetaObject::invokeMethod(&there, [&] {
            for (int i = 0; i < kMany; ++i) {
                QQuickImageResponse *r = p.requestImageResponse(QStringLiteral("/nowhere"), {});
                connect(r, &QQuickImageResponse::finished, &there, [&told, r] {
                    ++told;
                    delete r;
                }, Qt::QueuedConnection);
                // (told at different moments of the thread that decodes)
                for (int n = 0; n < i % 7; ++n)
                    QCoreApplication::processEvents();
            }
        });
        QTRY_COMPARE_WITH_TIMEOUT(told.load(), kMany, 30000);
        reader.quit();
        reader.wait();
    }

    void letGoBefore()
    {
        ThumbnailProvider p;
        for (int i = 0; i < 20000; ++i)
            delete p.requestImageResponse(QStringLiteral("/nowhere"), {});
    }
};

QTEST_MAIN(TestThumbnails)
#include "tst_thumbnails.moc"
