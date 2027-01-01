// HEIC pictures (an iPhone's, many phones' cameras') for everything here that
// reads pictures through Qt, which on Android has nothing for them: decoded by
// the system (Native.java, ImageDecoder), so no HEVC decoder comes with us.
#include <QImage>
#include <QImageIOHandler>
#include <QImageIOPlugin>
#include <QIODevice>
#include <QJniEnvironment>
#include <QJniObject>
#include <QVariant>

#include <android/bitmap.h>

#include <cstring>

namespace
{
constexpr char kClass[] = "io/github/damiankantorski/kmessaging/Native";

// the file's first box, "ftyp", names what it is: HEIF of a kind HEVC is in
bool isHeic(QIODevice *d)
{
    const QByteArray head = d ? d->peek(256) : QByteArray();
    if (head.size() < 16 || head.mid(4, 4) != "ftyp")
        return false;
    const auto *b = reinterpret_cast<const uchar *>(head.constData());
    const qsizetype end = qMin<qsizetype>(head.size(), qsizetype(b[0]) << 24 | b[1] << 16 | b[2] << 8 | b[3]);
    bool heif = false;
    for (qsizetype i = 8; i + 4 <= end; i += 4) {
        const QByteArray brand = head.mid(i, 4);
        // (the version stands between the main brand and the others)
        if (i == 12)
            continue;
        if (brand == "avif" || brand == "avis")
            return false;
        heif = heif || brand == "heic" || brand == "heix" || brand == "heim" || brand == "heis" || brand == "hevc" || brand == "hevx"
            || brand == "mif1" || brand == "msf1";
    }
    return heif;
}

class HeifHandler : public QImageIOHandler
{
public:
    bool canRead() const override
    {
        if (m_done || (m_data.isEmpty() && !isHeic(device())))
            return false;
        setFormat("heic");
        return true;
    }
    bool supportsOption(ImageOption o) const override { return o == Size || o == ScaledSize; }
    QVariant option(ImageOption o) const override
    {
        if (o == ScaledSize)
            return m_scaled;
        return o == Size ? QVariant(size()) : QVariant();
    }
    void setOption(ImageOption o, const QVariant &v) override
    {
        if (o == ScaledSize)
            m_scaled = v.toSize();
    }
    bool read(QImage *image) override
    {
        if (!canRead())
            return false;
        m_done = true;
        const QJniObject file = bytes();
        if (!file.isValid())
            return false;
        // (already turned the way the picture says, in sRGB)
        const QJniObject bitmap = QJniObject::callStaticObjectMethod(kClass, "heif", "([BII)Landroid/graphics/Bitmap;", file.object<jbyteArray>(),
                                                                     jint(m_scaled.isValid() ? m_scaled.width() : 0),
                                                                     jint(m_scaled.isValid() ? m_scaled.height() : 0));
        QJniEnvironment env;
        if (env.checkAndClearExceptions() || !bitmap.isValid())
            return false;
        AndroidBitmapInfo info;
        void *pixels = nullptr;
        if (AndroidBitmap_getInfo(env.jniEnv(), bitmap.object(), &info) != ANDROID_BITMAP_RESULT_SUCCESS || info.format != ANDROID_BITMAP_FORMAT_RGBA_8888)
            return false;
        const bool opaque = (info.flags & ANDROID_BITMAP_FLAGS_ALPHA_MASK) == ANDROID_BITMAP_FLAGS_ALPHA_OPAQUE;
        // (false when it is over the reader's limit)
        if (!allocateImage(QSize(int(info.width), int(info.height)), opaque ? QImage::Format_RGBX8888 : QImage::Format_RGBA8888_Premultiplied, image)
            || AndroidBitmap_lockPixels(env.jniEnv(), bitmap.object(), &pixels) != ANDROID_BITMAP_RESULT_SUCCESS)
            return false;
        for (int y = 0; y < image->height(); ++y)
            std::memcpy(image->scanLine(y), static_cast<const uchar *>(pixels) + size_t(y) * info.stride, size_t(info.width) * 4);
        AndroidBitmap_unlockPixels(env.jniEnv(), bitmap.object());
        // its memory now, not when Java gets to it
        bitmap.callMethod<void>("recycle");
        return !env.checkAndClearExceptions();
    }

private:
    QJniObject bytes() const
    {
        if (m_data.isEmpty() && device())
            m_data = device()->readAll();
        QJniEnvironment env;
        const auto n = jsize(m_data.size());
        jbyteArray a = n > 0 ? env->NewByteArray(n) : nullptr;
        if (!a) {
            env.checkAndClearExceptions();
            return {};
        }
        env->SetByteArrayRegion(a, 0, n, reinterpret_cast<const jbyte *>(m_data.constData()));
        return QJniObject::fromLocalRef(a);
    }
    QSize size() const
    {
        if (!m_size.isValid() && canRead()) {
            if (const QJniObject file = bytes(); file.isValid()) {
                // width and height in one number, 0 for a broken file
                const auto wh = QJniObject::callStaticMethod<jlong>(kClass, "heifSize", "([B)J", file.object<jbyteArray>());
                if (!QJniEnvironment().checkAndClearExceptions() && wh > 0)
                    m_size = QSize(int(wh >> 32), int(wh & 0x7fffffff));
            }
        }
        return m_size;
    }

    mutable QByteArray m_data;
    mutable QSize m_size;
    QSize m_scaled;
    bool m_done = false;
};
}

class AndroidHeifPlugin : public QImageIOPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QImageIOHandlerFactoryInterface_iid FILE "androidheif.json")

public:
    Capabilities capabilities(QIODevice *device, const QByteArray &format) const override
    {
        if (format.startsWith("hei"))
            return CanRead;
        return format.isEmpty() && isHeic(device) ? CanRead : Capabilities();
    }
    QImageIOHandler *create(QIODevice *device, const QByteArray &format) const override
    {
        auto *h = new HeifHandler;
        h->setDevice(device);
        h->setFormat(format);
        return h;
    }
};

#include "androidheif.moc"
