// The pictures' provider (src/thumbnails.cpp), asked as Qt Quick asks it: from
// a thread of its own, which lets go of an answer as soon as it is told that
// it is there. Until 0.11.0 the decoding thread could still be telling then,
// and the app ended now and then while a chat with photos was scrolled.
#include "thumbnails.h"

#include <QElapsedTimer>
#include <QImage>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <atomic>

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
