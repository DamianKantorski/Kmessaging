#include "desktop.h"
#include "openable.h"
#include "thumbnails.h"
#ifdef Q_OS_ANDROID
#include "androidplatform.h"
#endif

#include <QTimeZone>
#include <QInputMethod>
#include <QPointer>
#include <QThreadPool>

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QLocale>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPixmap>
#include <QStandardPaths>
#include <QTimer>
#include <QTextBoundaryFinder>
#include <QWindow>

#ifdef Q_OS_ANDROID
bool Desktop::s_phone = true;
#else
bool Desktop::s_phone = false;
#endif

bool Desktop::backgroundAllowed() const
{
#ifdef Q_OS_ANDROID
    return AndroidPlatform::leftAlone();
#else
    return true;
#endif
}

void Desktop::askBackground() const
{
#ifdef Q_OS_ANDROID
    AndroidPlatform::askToBeLeftAlone();
#endif
}

QString Desktop::ownBackgroundSwitch() const
{
#ifdef Q_OS_ANDROID
    return AndroidPlatform::ownBackgroundSwitch();
#else
    return {};
#endif
}

void Desktop::openAppDetails() const
{
#ifdef Q_OS_ANDROID
    AndroidPlatform::openAppDetails();
#endif
}

void Desktop::finishWord() const
{
    QObject *field = QGuiApplication::focusObject();
    const qsizetype held = field ? field->property("preeditText").toString().size() : 0;
    if (!held)
        return;
    const int at = field->property("cursorPosition").toInt() + int(held);
    // (on Android this alone would leave the cursor before the word)
    QGuiApplication::inputMethod()->commit();
    field->setProperty("cursorPosition", at);
}

void Desktop::setWindowLoaded(bool on)
{
    if (m_windowLoaded == on)
        return;
    m_windowLoaded = on;
    Q_EMIT windowLoadedChanged();
    if (!on)
        Q_EMIT windowUnloaded();
}

QUrl Desktop::fileUrl(const QString &path) const
{
    return path.isEmpty() ? QUrl() : QUrl::fromLocalFile(path);
}

QUrl Desktop::thumbUrl(const QString &path) const
{
    return ThumbnailProvider::urlFor(path);
}

QSize Desktop::pictureSize(const QString &path) const
{
    static QHash<QString, QSize> known;
    if (path.isEmpty())
        return {0, 0};
    if (const auto it = known.constFind(path); it != known.cend())
        return *it;
    const QImageReader reader(path);
    QSize size = reader.size();
    if (!size.isValid())
        size = {0, 0};
    else if (reader.transformation() & QImageIOHandler::TransformationRotate90)
        size.transpose();
    if (known.size() > 2000)
        known.clear();
    known.insert(path, size);
    return size;
}

QString Desktop::localPath(const QUrl &url) const
{
#ifdef Q_OS_ANDROID
    // picked in the system's chooser: a document, not a file. Everything here
    // works on files, so a copy under its own name
    if (url.scheme() == QLatin1String("content"))
        return AndroidPlatform::copyOf(url);
#endif
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

bool Desktop::fileExists(const QString &path) const
{
    return !path.isEmpty() && QFileInfo::exists(path);
}

void Desktop::openFile(const QString &path) const
{
#ifdef Q_OS_ANDROID
    // (other apps may not read our files by their paths)
    AndroidPlatform::open(path, mimeOf(path));
    return;
#endif
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void Desktop::openLink(const QString &link) const
{
    const QUrl url(link);
    if (openable(url))
        QDesktopServices::openUrl(url);
    else
        qWarning("a link that is not opened (%s:)", qPrintable(url.scheme().left(20)));
}

QUrl Desktop::saveFolder() const
{
    if (m_saveFolder.isEmpty() || !QFileInfo(m_saveFolder).isDir()) {
        m_saveFolder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        if (m_saveFolder.isEmpty() || !QFileInfo(m_saveFolder).isDir())
            m_saveFolder = QDir::homePath();
    }
    return QUrl::fromLocalFile(m_saveFolder);
}

bool Desktop::whatsAppHere(bool open) const
{
#ifdef Q_OS_ANDROID
    return AndroidPlatform::otherApp(QStringLiteral("com.whatsapp com.whatsapp.w4b"), open);
#else
    Q_UNUSED(open)
    return false;
#endif
}

void Desktop::showLoginCode(const QString &title, const QString &body) const
{
#ifdef Q_OS_ANDROID
    AndroidPlatform::loginCode(title, body);
#else
    Q_UNUSED(title)
    Q_UNUSED(body)
#endif
}

void Desktop::keepLit(bool on) const
{
#ifdef Q_OS_ANDROID
    AndroidPlatform::keepLit(on);
#else
    Q_UNUSED(on)
#endif
}

bool Desktop::pickMedia() const
{
#ifdef Q_OS_ANDROID
    return AndroidPlatform::pickMedia();
#else
    return false;
#endif
}

bool Desktop::shoot(bool film) const
{
#ifdef Q_OS_ANDROID
    return AndroidPlatform::shoot(film);
#else
    Q_UNUSED(film)
    return false;
#endif
}

void Desktop::keepInGallery(const QString &message, const QString &path)
{
#ifdef Q_OS_ANDROID
    // (which were: one the user deletes from the gallery stays deleted)
    const QString list = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/gallery-kept");
    if (!m_keptRead) {
        m_keptRead = true;
        if (QFile f(list); f.open(QIODevice::ReadOnly))
            for (const QByteArray &line : f.readAll().split('\n'))
                m_kept.insert(QString::fromUtf8(line));
    }
    if (message.isEmpty() || path.isEmpty() || m_kept.contains(message))
        return;
    m_kept.insert(message);
    QThreadPool::globalInstance()->start([message, path, mime = mimeOf(path), list] {
        if (!AndroidPlatform::toGallery(path, mime))
            return;
        if (QFile f(list); f.open(QIODevice::Append))
            f.write(message.toUtf8() + '\n');
    });
#else
    Q_UNUSED(message)
    Q_UNUSED(path)
#endif
}

void Desktop::saveAll(const QStringList &paths, const QUrl &folder)
{
    const QString dir = folder.toLocalFile();
    if (!dir.isEmpty())
        m_saveFolder = dir;
    QList<std::pair<QString, QString>> files;
    for (const QString &p : paths)
        files.append({p, mimeOf(p)});
    QThreadPool::globalInstance()->start([self = QPointer<Desktop>(this), files, dir] {
        int saved = 0;
        for (const auto &[path, mime] : files) {
#ifdef Q_OS_ANDROID
            saved += AndroidPlatform::toGallery(path, mime);
#else
            const QFileInfo f(path);
            QString to = QDir(dir).filePath(f.fileName());
            for (int n = 2; QFileInfo::exists(to) && n < 1000; ++n)
                to = QDir(dir).filePath(QStringLiteral("%1 (%2)%3").arg(f.completeBaseName()).arg(n)
                                            .arg(f.suffix().isEmpty() ? QString() : u'.' + f.suffix()));
            saved += !dir.isEmpty() && QFile::copy(path, to);
#endif
        }
        QMetaObject::invokeMethod(qApp, [self, saved, failed = int(files.size()) - saved] {
            if (self)
                Q_EMIT self->savedAll(saved, failed);
        }, Qt::QueuedConnection);
    });
}

QUrl Desktop::saveTarget(const QString &path) const
{
    return QUrl::fromLocalFile(QDir(saveFolder().toLocalFile()).filePath(QFileInfo(path).fileName()));
}

bool Desktop::saveCopy(const QString &path, const QUrl &target) const
{
#ifdef Q_OS_ANDROID
    if (target.scheme() == QLatin1String("content")) {
        QFile from(path), to(target.toString());
        if (!from.open(QIODevice::ReadOnly) || !to.open(QIODevice::WriteOnly))
            return false;
        while (!from.atEnd())
            if (const QByteArray piece = from.read(1 << 20); piece.isEmpty() || to.write(piece) != piece.size())
                return false;
        return true;
    }
#endif
    const QString dst = target.isLocalFile() ? target.toLocalFile() : target.toString();
    // (over itself: the copy would begin with its deletion)
    if (QFileInfo(path) == QFileInfo(dst))
        return QFileInfo::exists(path);
    if (QFileInfo::exists(dst))
        QFile::remove(dst);
    if (!QFile::copy(path, dst))
        return false;
    m_saveFolder = QFileInfo(dst).absolutePath();
    return true;
}

void Desktop::copyText(const QString &text) const
{
    QGuiApplication::clipboard()->setText(text);
}

bool Desktop::copyImage(const QString &path) const
{
    QImageReader reader(path);
    reader.setAutoTransform(true); // turned as the camera was held
    const QImage image = reader.read();
    if (image.isNull())
        return false;
    QGuiApplication::clipboard()->setImage(image);
    return true;
}

QString Desktop::mimeOf(const QString &path) const
{
    return QMimeDatabase().mimeTypeForFile(path).name();
}

QString Desktop::mimeIcon(const QString &mime) const
{
    const QMimeType type = QMimeDatabase().mimeTypeForName(mime);
    QStringList names{QString(mime).replace(u'/', u'-')};
    if (type.isValid())
        names << type.iconName() << type.genericIconName();
    // the app's own icons (all there is on Windows) have only a few of them
    if (mime.startsWith(QLatin1String("image/")))
        names << QStringLiteral("image-png");
    else if (mime.startsWith(QLatin1String("video/")))
        names << QStringLiteral("media-playback-start");
    else if (mime.startsWith(QLatin1String("audio/")))
        names << QStringLiteral("audio-volume-high");
    for (const QString &name : std::as_const(names))
        if (!name.isEmpty() && QIcon::hasThemeIcon(name))
            return name;
    return QStringLiteral("application-octet-stream");
}

double Desktop::fileSize(const QString &path) const
{
    return double(QFileInfo(path).size());
}

QString Desktop::formatSize(double bytes) const
{
    return QLocale().formattedDataSize(qint64(bytes), 1, QLocale::DataSizeTraditionalFormat);
}

QString Desktop::formatDuration(double ms) const
{
    const qint64 s = qint64(ms / 1000.0 + 0.5);
    if (s >= 3600)
        return QStringLiteral("%1:%2:%3").arg(s / 3600).arg((s / 60) % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

namespace {
// Local time through a QTimeZone kept for the session: plain local-time
// QDateTimes call tzset() on every conversion, and every bubble formats a
// time or two as it scrolls in.
const QTimeZone &localZone()
{
    // by its IANA id: systemTimeZone() can hand back the LocalTime zone,
    // which converts through the C library again (tzset each time)
    static const QTimeZone tz = [] {
        QTimeZone z(QTimeZone::systemTimeZoneId());
        return z.isValid() ? z : QTimeZone::systemTimeZone();
    }();
    return tz;
}

QDateTime localTime(double ms)
{
    return QDateTime::fromMSecsSinceEpoch(qint64(ms), localZone());
}

QDate localToday()
{
    return QDateTime::currentDateTime(localZone()).date();
}
} // namespace

bool Desktop::sameDay(double a, double b) const
{
    return localTime(a).date() == localTime(b).date();
}

namespace {
// Unicode's Extended_Pictographic, in ranges (emoji-data.txt, condensed);
// regional indicators and skin tone modifiers are matched apart
bool pictographic(char32_t c)
{
    static constexpr struct { char32_t lo, hi; } ranges[] = {
        {0x00A9, 0x00A9}, {0x00AE, 0x00AE}, {0x203C, 0x203C}, {0x2049, 0x2049}, {0x2122, 0x2122},
        {0x2139, 0x2139}, {0x2194, 0x2199}, {0x21A9, 0x21AA}, {0x231A, 0x231B}, {0x2328, 0x2328},
        {0x2388, 0x2388}, {0x23CF, 0x23CF}, {0x23E9, 0x23F3}, {0x23F8, 0x23FA}, {0x24C2, 0x24C2},
        {0x25AA, 0x25AB}, {0x25B6, 0x25B6}, {0x25C0, 0x25C0}, {0x25FB, 0x25FE}, {0x2600, 0x27BF},
        {0x2934, 0x2935}, {0x2B05, 0x2B07}, {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50}, {0x2B55, 0x2B55},
        {0x3030, 0x3030}, {0x303D, 0x303D}, {0x3297, 0x3297}, {0x3299, 0x3299},
        {0x1F000, 0x1F1E5}, {0x1F200, 0x1F3FA}, {0x1F400, 0x1FAFF}, {0x1FC00, 0x1FFFD},
    };
    for (const auto &r : ranges)
        if (c >= r.lo && c <= r.hi)
            return true;
    return false;
}

bool regional(char32_t c) { return c >= 0x1F1E6 && c <= 0x1F1FF; }

// one grapheme of an emoji: a pictograph, a flag, or a keycap (1️⃣), with
// what may follow: variation selectors, skin tones, ZWJ parts, tag letters
bool emojiCluster(QStringView g)
{
    const QList<uint> cps = g.toUcs4();
    if (cps.isEmpty())
        return false;
    const char32_t first = cps.first();
    bool keycapBase = (first >= u'0' && first <= u'9') || first == u'#' || first == u'*';
    if (!pictographic(first) && !regional(first) && !keycapBase)
        return false;
    bool keycap = false;
    for (qsizetype i = 1; i < cps.size(); ++i) {
        const char32_t c = cps.at(i);
        if (c == 0x20E3)
            keycap = true;
        else if (!(c == 0x200D || c == 0xFE0F || c == 0xFE0E || (c >= 0x1F3FB && c <= 0x1F3FF)
                   || (c >= 0xE0020 && c <= 0xE007F) || pictographic(c) || regional(c)))
            return false;
    }
    return !keycapBase || keycap;
}
} // namespace

bool Desktop::isJumbo(const QString &text) const
{
    if (text.isEmpty() || text.size() > 48)
        return false;
    QTextBoundaryFinder f(QTextBoundaryFinder::Grapheme, text);
    int count = 0;
    qsizetype start = 0;
    while (f.toNextBoundary() != -1) {
        const QStringView g = QStringView(text).mid(start, f.position() - start);
        start = f.position();
        if (g.trimmed().isEmpty())
            continue;
        if (!emojiCluster(g) || ++count > 3)
            return false;
    }
    return count > 0;
}

QString Desktop::initials(const QString &name) const
{
    // words are runs of letters: "Anna-Lee" gives AL, "+48 600 …" nothing
    QString out;
    int taken = 0;
    bool inWord = false;
    for (const uint u : name.toUcs4()) {
        if (taken == 2)
            break;
        const char32_t c = u;
        if (!QChar::isLetter(c)) {
            inWord = false;
            continue;
        }
        if (!inWord) {
            out += QString::fromUcs4(&c, 1).toUpper();
            ++taken;
        }
        inWord = true;
    }
    return out;
}

QString Desktop::formatTime(double ms) const
{
    return QLocale().toString(localTime(ms).time(), QLocale::ShortFormat);
}

QString Desktop::formatDay(double ms) const
{
    const QDate d = localTime(ms).date();
    const QDate today = localToday();
    if (d == today)
        return tr("Today");
    if (d == today.addDays(-1))
        return tr("Yesterday");
    if (d.daysTo(today) < 7)
        return QLocale().dayName(d.dayOfWeek(), QLocale::LongFormat);
    return QLocale().toString(d, QLocale::LongFormat);
}

QString Desktop::formatListTime(double ms) const
{
    if (ms <= 0)
        return {};
    const QDateTime t = localTime(ms);
    const QDate today = localToday();
    if (t.date() == today)
        return QLocale().toString(t.time(), QLocale::ShortFormat);
    if (t.date() == today.addDays(-1))
        return tr("Yesterday");
    if (t.date().daysTo(today) < 7)
        return QLocale().dayName(t.date().dayOfWeek(), QLocale::ShortFormat);
    return QLocale().toString(t.date(), QLocale::ShortFormat);
}

QString Desktop::territory() const
{
    return QLocale::territoryToCode(QLocale::system().territory());
}

int Desktop::keyboardModifiers() const
{
    return int(QGuiApplication::queryKeyboardModifiers());
}

double Desktop::now() const
{
    return double(QDateTime::currentMSecsSinceEpoch());
}

bool Desktop::clipboardHasImage() const
{
    const QMimeData *md = QGuiApplication::clipboard()->mimeData();
    return md && md->hasImage();
}

bool Desktop::clipboardHasText() const
{
    const QMimeData *md = QGuiApplication::clipboard()->mimeData();
    return md && md->hasText();
}

QString Desktop::clipboardText() const
{
    return QGuiApplication::clipboard()->text();
}

QStringList Desktop::clipboardFiles() const
{
    const QMimeData *md = QGuiApplication::clipboard()->mimeData();
    if (!md || !md->hasUrls())
        return {};
    QStringList files;
    for (const QUrl &url : md->urls()) {
        // (a link copied in a browser: its text is pasted)
        if (!url.isLocalFile())
            return {};
        const QFileInfo file(url.toLocalFile());
        if (file.isFile())
            files << file.absoluteFilePath();
    }
    return files;
}

QString Desktop::clipboardImageToFile() const
{
    const QMimeData *md = QGuiApplication::clipboard()->mimeData();
    if (!md || !md->hasImage())
        return {};
    const QImage img = qvariant_cast<QImage>(md->imageData());
    if (img.isNull())
        return {};
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(dir);
    const QString path = QDir(dir).filePath(QStringLiteral("paste-%1.png").arg(QDateTime::currentMSecsSinceEpoch()));
    return img.save(path, "PNG") ? path : QString();
}
