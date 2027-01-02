#include "settings.h"

#include "emojifont.h"

#include <QUrl>
#include "platform.h"

#include <QFileInfo>
#include <QFontInfo>
#include <QGuiApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QStandardPaths>
#include <QSettings>

#include <utility>
#include <QUrl>
#include <QWheelEvent>
#include <QWindow>

#include <algorithm>
#include <cmath>

namespace {
QSettings store()
{
    return QSettings(QStringLiteral("kmessaging"), QStringLiteral("settings"));
}

struct Builtin {
    const char *id;
    const char *name;
    int tileWidth; // logical px one tile is drawn at; the file holds it at ~2x
};
// seamless tiles in assets/backgrounds, served from qrc:/backgrounds/<id>.jpg
constexpr Builtin kBackgrounds[] = {
    {"blekitny", QT_TRANSLATE_NOOP("Settings", "Sky"), 1024},
    {"mietowy", QT_TRANSLATE_NOOP("Settings", "Mint"), 512},
    {"grafitowy", QT_TRANSLATE_NOOP("Settings", "Graphite"), 1024},
    {"gory", QT_TRANSLATE_NOOP("Settings", "Mountains"), 627},
};

const Builtin *builtin(const QString &id)
{
    for (const auto &b : kBackgrounds)
        if (id == QLatin1String(b.id))
            return &b;
    return nullptr;
}

QUrl builtinSource(const Builtin &b)
{
    return QUrl(QStringLiteral("qrc:/backgrounds/%1.jpg").arg(QLatin1String(b.id)));
}

constexpr double kZoomSteps[] = {0.6, 0.7, 0.8, 0.9, 1.0, 1.1, 1.25, 1.4, 1.6, 1.8, 2.0};

// WCAG relative luminance
double luminance(const QColor &c)
{
    auto ch = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * ch(c.redF()) + 0.7152 * ch(c.greenF()) + 0.0722 * ch(c.blueF());
}

double contrast(const QColor &a, const QColor &b)
{
    const double la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}
} // namespace

Settings *Settings::s_instance = nullptr;

Settings::Settings(QObject *parent)
    : QObject(parent)
{
    s_instance = this;
    // the real size the system font renders at; scaling this keeps chat text
    // exactly the theme's size at 100% (again when the system's font changes:
    // Windows' text size, a new theme font)
    updateBasePixelSize();
    connect(qGuiApp, &QGuiApplication::fontChanged, this, [this] {
        updateBasePixelSize();
        Q_EMIT fontScaleChanged();
        Q_EMIT listFontScaleChanged();
    });

    QSettings s = store();
    m_background = s.value(QStringLiteral("background"), m_background).toString();
    m_currentService = s.value(QStringLiteral("currentService"), m_currentService).toString();
    // a built-in one that no longer ships (e.g. "kremowy" before 0.6.1)
    if (m_background != QLatin1String("none") && m_background != QLatin1String("custom") && !builtin(m_background))
        m_background = QStringLiteral("none");
    m_customBackground = s.value(QStringLiteral("customBackground")).toString();
    m_customTiled = s.value(QStringLiteral("customTiled"), true).toBool();
    m_backgroundOpacity = std::clamp(s.value(QStringLiteral("backgroundOpacity"), 1.0).toDouble(), 0.1, 1.0);
    m_serviceBackgrounds = s.value(QStringLiteral("serviceBackgrounds")).toMap();
    m_fontScale = std::clamp(s.value(QStringLiteral("fontScale"), 1.0).toDouble(), 0.7, 2.0);
    m_listFontScale = std::clamp(s.value(QStringLiteral("listFontScale"), 1.0).toDouble(), 0.7, 2.0);
    m_headerIconScale = std::clamp(s.value(QStringLiteral("headerIconScale"), 1.0).toDouble(), 0.7, 2.0);
    m_uiScale = std::clamp(s.value(QStringLiteral("uiScale"), 1.0).toDouble(), kZoomSteps[0], kZoomSteps[std::size(kZoomSteps) - 1]);
    m_ownBubble = QColor(s.value(QStringLiteral("ownBubble")).toString());
    m_otherBubble = QColor(s.value(QStringLiteral("otherBubble")).toString());
    m_spellcheck = s.value(QStringLiteral("spellcheck"), true).toBool();
    m_spellAutoLanguage = s.value(QStringLiteral("spellAutoLanguage"), false).toBool();
    m_autostartAsked = s.value(QStringLiteral("autostart"), false).toBool();
#ifdef Q_OS_WIN
    const bool ownEmoji = true; // Windows 10's lack the newer ones
#else
    const bool ownEmoji = false;
#endif
    m_ownEmoji = emojifont::available() && s.value(QStringLiteral("ownEmoji"), ownEmoji).toBool();
    if (m_ownEmoji)
        m_ownEmoji = emojifont::use(true);
    m_emojiHints = s.value(QStringLiteral("emojiHints"), true).toBool();
    m_cacheLimitMb = std::max(0, s.value(QStringLiteral("cacheLimitMb"), 0).toInt());
    m_animations = s.value(QStringLiteral("animations"), true).toBool();
    m_animationSpeed = std::clamp(s.value(QStringLiteral("animationSpeed"), 1.0).toDouble(), 0.25, 4.0);
    m_dustSpeed = std::clamp(s.value(QStringLiteral("crumbleSpeed"), 1.0).toDouble(), 0.25, 4.0);
    m_notificationsToLinked = s.value(QStringLiteral("notificationsToLinked"), true).toBool();
    m_saveToGallery = s.value(QStringLiteral("saveToGallery"), true).toBool();
    m_galleryFrom = s.value(QStringLiteral("galleryFrom"), 0).toDouble();
    if (m_galleryFrom <= 0) {
        m_galleryFrom = double(QDateTime::currentMSecsSinceEpoch());
        s.setValue(QStringLiteral("galleryFrom"), m_galleryFrom);
    }
    m_backgroundExplained = s.value(QStringLiteral("backgroundExplained"), false).toBool();
    m_linksExplained = s.value(QStringLiteral("linksExplained"), false).toBool();
    m_linkLock = std::clamp(s.value(QStringLiteral("linkLock"), 0).toInt(), 0, 2);
    m_linkTellPassword = s.value(QStringLiteral("linkTellPassword"), true).toBool();
    m_linkLevel = std::clamp(s.value(QStringLiteral("linkLevel"), 0).toInt(), 0, 3);
    m_linkReuse = s.value(QStringLiteral("linkReuse"), true).toBool();
    m_hideDeleted = s.value(QStringLiteral("hideDeleted"), false).toBool();
    m_groupMedia = s.value(QStringLiteral("groupMedia"), true).toBool();
    m_mediaQuality = std::clamp(s.value(QStringLiteral("mediaQuality"), 0).toInt(), 0, 2);
    m_linkPreviews = std::clamp(s.value(QStringLiteral("linkPreviews"), 1).toInt(), 0, 2);
    m_linkPreviewSites = s.value(QStringLiteral("linkPreviewSites")).toStringList();
    m_bubbleStyle = std::clamp(s.value(QStringLiteral("bubbleStyle"), 0).toInt(), 0, 1);
    m_bubbleTilt = std::clamp(s.value(QStringLiteral("bubbleTilt"), 0).toInt(), 0, 30);
    m_bubbleRounding = std::clamp(s.value(QStringLiteral("bubbleRounding"), 1.25).toDouble(), 0.2, 1.25);
    m_animatedStickers = s.value(QStringLiteral("animatedStickers"), true).toBool();
    m_selfAvatar = s.value(QStringLiteral("selfAvatar")).toString();
    if (!m_selfAvatar.isEmpty() && !QFileInfo::exists(m_selfAvatar))
        m_selfAvatar.clear();
    m_bubbleAvatars = std::clamp(s.value(QStringLiteral("bubbleAvatars"), 0).toInt(), 0, 2);

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, &Settings::save);
}

Settings::~Settings()
{
    if (s_instance == this)
        s_instance = nullptr;
    if (m_saveTimer.isActive())
        save();
}

void Settings::scheduleSave()
{
    if (m_holdSaving)
        m_unsaved = true;
    else
        m_saveTimer.start();
}

void Settings::holdSaving(bool on)
{
    if (m_holdSaving == on)
        return;
    if (on && m_saveTimer.isActive()) {
        m_saveTimer.stop();
        save();
    }
    m_holdSaving = on;
    if (!on && std::exchange(m_unsaved, false))
        scheduleSave();
}

void Settings::save() const
{
    QSettings s = store();
    s.setValue(QStringLiteral("currentService"), m_currentService);
    s.setValue(QStringLiteral("background"), m_background);
    s.setValue(QStringLiteral("customBackground"), m_customBackground);
    s.setValue(QStringLiteral("backgroundOpacity"), m_backgroundOpacity);
    s.setValue(QStringLiteral("customTiled"), m_customTiled);
    s.setValue(QStringLiteral("serviceBackgrounds"), m_serviceBackgrounds);
    s.setValue(QStringLiteral("fontScale"), m_fontScale);
    s.setValue(QStringLiteral("listFontScale"), m_listFontScale);
    s.setValue(QStringLiteral("headerIconScale"), m_headerIconScale);
    if (emojifont::available())
        s.setValue(QStringLiteral("ownEmoji"), m_ownEmoji);
    s.setValue(QStringLiteral("uiScale"), m_uiScale);
    s.setValue(QStringLiteral("ownBubble"), m_ownBubble.isValid() ? m_ownBubble.name() : QString());
    s.setValue(QStringLiteral("otherBubble"), m_otherBubble.isValid() ? m_otherBubble.name() : QString());
    s.setValue(QStringLiteral("spellcheck"), m_spellcheck);
    s.setValue(QStringLiteral("spellAutoLanguage"), m_spellAutoLanguage);
    s.setValue(QStringLiteral("autostart"), m_autostartAsked);
    s.setValue(QStringLiteral("emojiHints"), m_emojiHints);
    s.setValue(QStringLiteral("cacheLimitMb"), m_cacheLimitMb);
    s.setValue(QStringLiteral("mediaQuality"), m_mediaQuality);
    s.setValue(QStringLiteral("crumbleSpeed"), m_dustSpeed);
    s.setValue(QStringLiteral("animations"), m_animations);
    s.setValue(QStringLiteral("animationSpeed"), m_animationSpeed);
    s.setValue(QStringLiteral("hideDeleted"), m_hideDeleted);
    s.setValue(QStringLiteral("linksExplained"), m_linksExplained);
    s.setValue(QStringLiteral("backgroundExplained"), m_backgroundExplained);
    s.setValue(QStringLiteral("saveToGallery"), m_saveToGallery);
    s.setValue(QStringLiteral("galleryFrom"), m_galleryFrom);
    s.setValue(QStringLiteral("linkLock"), m_linkLock);
    s.setValue(QStringLiteral("linkTellPassword"), m_linkTellPassword);
    s.setValue(QStringLiteral("linkLevel"), m_linkLevel);
    s.setValue(QStringLiteral("linkReuse"), m_linkReuse);
    s.setValue(QStringLiteral("notificationsToLinked"), m_notificationsToLinked);
    s.setValue(QStringLiteral("groupMedia"), m_groupMedia);
    s.setValue(QStringLiteral("linkPreviews"), m_linkPreviews);
    s.setValue(QStringLiteral("linkPreviewSites"), m_linkPreviewSites);
    s.setValue(QStringLiteral("bubbleStyle"), m_bubbleStyle);
    s.setValue(QStringLiteral("bubbleTilt"), m_bubbleTilt);
    s.setValue(QStringLiteral("bubbleRounding"), m_bubbleRounding);
    s.setValue(QStringLiteral("animatedStickers"), m_animatedStickers);
    s.setValue(QStringLiteral("selfAvatar"), m_selfAvatar);
    s.setValue(QStringLiteral("bubbleAvatars"), m_bubbleAvatars);
}

void Settings::setCurrentService(const QString &s)
{
    if (m_currentService == s)
        return;
    m_currentService = s;
    Q_EMIT currentServiceChanged();
    scheduleSave();
}

void Settings::setBackground(const QString &id)
{
    if (m_background == id)
        return;
    m_background = id;
    Q_EMIT backgroundChanged();
    scheduleSave();
}

void Settings::setCustomBackground(const QString &path)
{
    if (m_customBackground == path && m_background == QLatin1String("custom"))
        return;
    m_customBackground = path;
    m_background = path.isEmpty() ? QStringLiteral("none") : QStringLiteral("custom");
    Q_EMIT backgroundChanged();
    scheduleSave();
}

QUrl Settings::backgroundSource() const
{
    if (m_background == QLatin1String("custom"))
        return QFileInfo::exists(m_customBackground) ? QUrl::fromLocalFile(m_customBackground) : QUrl();
    if (const Builtin *b = builtin(m_background))
        return builtinSource(*b);
    return {};
}

QVariantMap Settings::backgroundFor(const QString &service, const QVariantMap &) const
{
    QVariantMap out{{QStringLiteral("background"), m_background},
                    {QStringLiteral("customBackground"), m_customBackground},
                    {QStringLiteral("customTiled"), m_customTiled},
                    {QStringLiteral("backgroundOpacity"), m_backgroundOpacity}};
    const QVariantMap own = service.isEmpty() ? QVariantMap() : m_serviceBackgrounds.value(service).toMap();
    for (auto it = own.begin(); it != own.end(); ++it)
        out.insert(it.key(), it.value());
    out[QStringLiteral("own")] = !own.isEmpty();

    const QString id = out.value(QStringLiteral("background")).toString();
    const QString file = out.value(QStringLiteral("customBackground")).toString();
    const bool custom = id == QLatin1String("custom");
    const Builtin *b = custom ? nullptr : builtin(id);
    QUrl source;
    if (b)
        source = builtinSource(*b);
    else if (custom && QFileInfo::exists(file))
        source = QUrl::fromLocalFile(file);
    out[QStringLiteral("source")] = source;
    // (from the file these may come as text)
    out[QStringLiteral("tiled")] = !custom || out.value(QStringLiteral("customTiled")).toBool();
    out[QStringLiteral("customTiled")] = out.value(QStringLiteral("customTiled")).toBool();
    out[QStringLiteral("backgroundOpacity")] =
        std::clamp(out.value(QStringLiteral("backgroundOpacity")).toDouble(), 0.1, 1.0);
    out[QStringLiteral("tileLogicalWidth")] = b ? b->tileWidth : 0;
    // the header only, no decode
    const QImageReader reader(custom ? file : QString());
    const QSize size = custom ? reader.size() : QSize();
    out[QStringLiteral("tileDecodeWidth")] = size.width() > 2048 ? 2048 : 0;
    // a tile as it will be decoded (a built-in one at its logical width, they
    // are square), so that the pane can ask for a part of it; none for a
    // picture turned by its EXIF, where the two would not agree
    QSize tile = b ? QSize(b->tileWidth, b->tileWidth) : size.isValid() && reader.transformation() == QImageIOHandler::TransformationNone ? size : QSize(0, 0);
    if (!b && tile.width() > 2048)
        tile = QSize(2048, qRound(tile.height() * 2048.0 / tile.width()));
    out[QStringLiteral("tileSize")] = tile;
    return out;
}

void Settings::setBackgroundFor(const QString &service, const QString &key, const QVariant &value)
{
    static const QStringList keys{QStringLiteral("background"), QStringLiteral("customBackground"),
                                  QStringLiteral("customTiled"), QStringLiteral("backgroundOpacity")};
    if (!keys.contains(key))
        return;
    if (service.isEmpty()) {
        setProperty(key.toLatin1().constData(), value);
        // for all networks means all of them: a background picked here takes
        // the place of their own ones; how strong it is or how it lies
        // changes in theirs too
        if (m_serviceBackgrounds.isEmpty())
            return;
        if (key == QLatin1String("background") || key == QLatin1String("customBackground")) {
            m_serviceBackgrounds.clear();
        } else {
            for (QVariant &v : m_serviceBackgrounds) {
                QVariantMap own = v.toMap();
                own.insert(key, value);
                v = own;
            }
        }
        Q_EMIT backgroundChanged();
        scheduleSave();
        return;
    }
    const QVariantMap now = backgroundFor(service);
    QVariantMap own;
    for (const QString &k : keys)
        own.insert(k, now.value(k));
    own.insert(key, value);
    // a picture chosen is a picture shown, as in the common one
    if (key == QLatin1String("customBackground"))
        own.insert(QStringLiteral("background"), value.toString().isEmpty() ? QStringLiteral("none") : QStringLiteral("custom"));
    m_serviceBackgrounds.insert(service, own);
    Q_EMIT backgroundChanged();
    scheduleSave();
}

void Settings::clearBackgroundFor(const QString &service)
{
    if (!m_serviceBackgrounds.remove(service))
        return;
    Q_EMIT backgroundChanged();
    scheduleSave();
}

int Settings::tileLogicalWidth() const
{
    const Builtin *b = builtin(m_background);
    return b ? b->tileWidth : 0;
}

int Settings::tileDecodeWidth() const
{
    if (m_background != QLatin1String("custom"))
        return 0;
    // the header only, no decode
    const QSize sz = QImageReader(m_customBackground).size();
    return sz.width() > 2048 ? 2048 : 0;
}

void Settings::setCustomTiled(bool t)
{
    if (m_customTiled == t)
        return;
    m_customTiled = t;
    Q_EMIT backgroundChanged();
    scheduleSave();
}

void Settings::setBackgroundOpacity(double o)
{
    o = std::clamp(o, 0.1, 1.0);
    if (qFuzzyCompare(m_backgroundOpacity, o))
        return;
    m_backgroundOpacity = o;
    Q_EMIT backgroundChanged();
    scheduleSave();
}

void Settings::setFontScale(double s)
{
    s = std::clamp(std::round(s * 20.0) / 20.0, 0.7, 2.0);
    if (qFuzzyCompare(m_fontScale, s))
        return;
    m_fontScale = s;
    Q_EMIT fontScaleChanged();
    scheduleSave();
}

double Settings::basePointSize()
{
    return QGuiApplication::font().pointSizeF();
}

int Settings::chatPixelSize() const
{
    return std::max(8, int(std::lround(m_basePixelSize * m_fontScale)));
}

int Settings::chatSmallPixelSize() const
{
    return std::max(7, int(std::lround(m_basePixelSize * m_fontScale * 0.85)));
}

int Settings::chatJumboPixelSize() const
{
    return int(std::lround(m_basePixelSize * m_fontScale * 2.6));
}

void Settings::updateBasePixelSize()
{
    m_basePixelSize = QFontInfo(QGuiApplication::font()).pixelSize();
    if (m_basePixelSize <= 0)
        m_basePixelSize = 13;
}

bool Settings::ownEmojiAvailable() const
{
    return emojifont::available();
}

void Settings::setOwnEmoji(bool on)
{
    if (m_ownEmoji == on || !emojifont::use(on))
        return;
    m_ownEmoji = on;
    Q_EMIT ownEmojiChanged();
    scheduleSave();
}

QString Settings::emojiFamily(const QString &emoji, bool) const
{
    return emojifont::familyFor(emoji);
}

QString Settings::emojiHtml(const QString &html, bool) const
{
    return emojifont::html(html);
}

void Settings::setListFontScale(double s)
{
    s = std::clamp(std::round(s * 20.0) / 20.0, 0.7, 2.0);
    if (qFuzzyCompare(m_listFontScale, s))
        return;
    m_listFontScale = s;
    Q_EMIT listFontScaleChanged();
    scheduleSave();
}

void Settings::setHeaderIconScale(double s)
{
    s = std::clamp(std::round(s * 20.0) / 20.0, 0.7, 2.0);
    if (qFuzzyCompare(m_headerIconScale, s))
        return;
    m_headerIconScale = s;
    Q_EMIT headerIconScaleChanged();
    scheduleSave();
}

int Settings::listPixelSize() const
{
    return std::max(8, int(std::lround(m_basePixelSize * m_listFontScale)));
}

// as Kirigami's small font is to the normal one
int Settings::listSmallPixelSize() const
{
    return std::max(7, int(std::lround(m_basePixelSize * m_listFontScale * 0.85)));
}

void Settings::setUiScale(double s)
{
    s = std::clamp(s, kZoomSteps[0], kZoomSteps[std::size(kZoomSteps) - 1]);
    if (qFuzzyCompare(m_uiScale, s))
        return;
    m_uiScale = s;
    Q_EMIT uiScaleChanged();
    scheduleSave();
}

void Settings::attachZoom(QWindow *window)
{
    if (window)
        window->installEventFilter(this);
}

bool Settings::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Wheel) {
        auto *we = static_cast<QWheelEvent *>(event);
        if (we->modifiers() & Qt::ControlModifier) {
            // a touchpad sends many small deltas: one step per notch's worth
            m_wheelAccumulated += we->angleDelta().y();
            while (m_wheelAccumulated >= 120) {
                zoomIn();
                m_wheelAccumulated -= 120;
            }
            while (m_wheelAccumulated <= -120) {
                zoomOut();
                m_wheelAccumulated += 120;
            }
            return true;
        }
        m_wheelAccumulated = 0;
    }
    return QObject::eventFilter(watched, event);
}

void Settings::zoomIn()
{
    for (double z : kZoomSteps)
        if (z > m_uiScale + 0.001) {
            setUiScale(z);
            return;
        }
}

void Settings::zoomOut()
{
    for (auto it = std::rbegin(kZoomSteps); it != std::rend(kZoomSteps); ++it)
        if (*it < m_uiScale - 0.001) {
            setUiScale(*it);
            return;
        }
}

void Settings::zoomReset()
{
    setUiScale(1.0);
}

void Settings::setOwnBubble(const QColor &c)
{
    if (m_ownBubble == c)
        return;
    m_ownBubble = c;
    Q_EMIT bubblesChanged();
    scheduleSave();
}

void Settings::setOtherBubble(const QColor &c)
{
    if (m_otherBubble == c)
        return;
    m_otherBubble = c;
    Q_EMIT bubblesChanged();
    scheduleSave();
}

void Settings::useThemeBubble(bool own)
{
    if (own)
        setOwnBubble(QColor());
    else
        setOtherBubble(QColor());
}

void Settings::setSpellcheck(bool on)
{
    if (m_spellcheck == on)
        return;
    m_spellcheck = on;
    Q_EMIT typingChanged();
    scheduleSave();
}

void Settings::setSpellAutoLanguage(bool on)
{
    if (m_spellAutoLanguage == on)
        return;
    m_spellAutoLanguage = on;
    Q_EMIT typingChanged();
    scheduleSave();
}

bool Settings::autostart() const
{
    return Platform::get().autostartOnlyAsked() ? m_autostartAsked : Platform::get().autostart();
}

void Settings::setAutostart(bool on)
{
    if (Platform::get().setAutostart(on)) {
        m_autostartAsked = on;
        m_autostartError.clear();
        scheduleSave();
    } else {
        m_autostartError = on ? tr("Could not write %1").arg(Platform::get().autostartPlace())
                              : tr("Could not remove %1").arg(Platform::get().autostartPlace());
    }
    Q_EMIT autostartChanged();
}

void Settings::setCacheLimitMb(int mb)
{
    mb = std::max(0, mb);
    if (m_cacheLimitMb == mb)
        return;
    m_cacheLimitMb = mb;
    Q_EMIT cacheLimitChanged();
    scheduleSave();
}

void Settings::setEmojiHints(bool on)
{
    if (m_emojiHints == on)
        return;
    m_emojiHints = on;
    Q_EMIT typingChanged();
    scheduleSave();
}

void Settings::setAnimations(bool on)
{
    if (m_animations == on)
        return;
    m_animations = on;
    Q_EMIT animationsChanged();
    scheduleSave();
}

void Settings::setAnimationSpeed(double s)
{
    s = std::clamp(std::round(s * 100.0) / 100.0, 0.25, 4.0);
    if (qFuzzyCompare(m_animationSpeed, s))
        return;
    m_animationSpeed = s;
    Q_EMIT animationsChanged();
    scheduleSave();
}

void Settings::setDustSpeed(double s)
{
    s = std::clamp(std::round(s * 100.0) / 100.0, 0.25, 4.0);
    if (qFuzzyCompare(m_dustSpeed, s))
        return;
    m_dustSpeed = s;
    Q_EMIT dustSpeedChanged();
    scheduleSave();
}

void Settings::setNotificationsToLinked(bool on)
{
    if (m_notificationsToLinked == on)
        return;
    m_notificationsToLinked = on;
    Q_EMIT notificationsToLinkedChanged();
    scheduleSave();
}

void Settings::setSaveToGallery(bool on)
{
    if (m_saveToGallery == on)
        return;
    m_saveToGallery = on;
    Q_EMIT saveToGalleryChanged();
    scheduleSave();
}

void Settings::setBackgroundExplained(bool on)
{
    if (m_backgroundExplained == on)
        return;
    m_backgroundExplained = on;
    Q_EMIT backgroundExplainedChanged();
    scheduleSave();
}

void Settings::setLinksExplained(bool on)
{
    if (m_linksExplained == on)
        return;
    m_linksExplained = on;
    Q_EMIT linksChanged();
    scheduleSave();
}

void Settings::setLinkLock(int lock)
{
    lock = std::clamp(lock, 0, 2);
    if (m_linkLock == lock)
        return;
    m_linkLock = lock;
    Q_EMIT linksChanged();
    scheduleSave();
}

void Settings::setLinkLevel(int level)
{
    level = std::clamp(level, 0, 3);
    if (m_linkLevel == level)
        return;
    m_linkLevel = level;
    Q_EMIT linksChanged();
    scheduleSave();
}

void Settings::setLinkReuse(bool on)
{
    if (m_linkReuse == on)
        return;
    m_linkReuse = on;
    Q_EMIT linksChanged();
    scheduleSave();
}

void Settings::setLinkTellPassword(bool on)
{
    if (m_linkTellPassword == on)
        return;
    m_linkTellPassword = on;
    Q_EMIT linksChanged();
    scheduleSave();
}

void Settings::setHideDeleted(bool on)
{
    if (m_hideDeleted == on)
        return;
    m_hideDeleted = on;
    Q_EMIT hideDeletedChanged();
    scheduleSave();
}

void Settings::setGroupMedia(bool on)
{
    if (m_groupMedia == on)
        return;
    m_groupMedia = on;
    Q_EMIT groupMediaChanged();
    scheduleSave();
}

void Settings::setMediaQuality(int quality)
{
    quality = std::clamp(quality, 0, 2);
    if (m_mediaQuality == quality)
        return;
    m_mediaQuality = quality;
    Q_EMIT mediaQualityChanged();
    scheduleSave();
}

void Settings::setLinkPreviews(int mode)
{
    mode = std::clamp(mode, 0, 2);
    if (m_linkPreviews == mode)
        return;
    m_linkPreviews = mode;
    Q_EMIT linkPreviewsChanged();
    scheduleSave();
}

bool Settings::addLinkPreviewSite(const QString &typed)
{
    QString t = typed.trimmed().toLower();
    if (t.isEmpty())
        return false;
    if (!t.contains(QStringLiteral("://")))
        t.prepend(QStringLiteral("https://"));
    QString host = QUrl(t).host();
    if (host.startsWith(QStringLiteral("www.")))
        host = host.mid(4);
    if (host.isEmpty() || !host.contains(u'.'))
        return false;
    if (!m_linkPreviewSites.contains(host)) {
        m_linkPreviewSites << host;
        m_linkPreviewSites.sort();
        Q_EMIT linkPreviewsChanged();
        scheduleSave();
    }
    return true;
}

void Settings::removeLinkPreviewSite(const QString &site)
{
    if (m_linkPreviewSites.removeAll(site) > 0) {
        Q_EMIT linkPreviewsChanged();
        scheduleSave();
    }
}

void Settings::setBubbleStyle(int style)
{
    style = std::clamp(style, 0, 1);
    if (m_bubbleStyle == style)
        return;
    m_bubbleStyle = style;
    Q_EMIT bubblesChanged();
    scheduleSave();
}

void Settings::setBubbleTilt(int degrees)
{
    degrees = std::clamp(degrees, 0, 30);
    if (m_bubbleTilt == degrees)
        return;
    m_bubbleTilt = degrees;
    Q_EMIT bubblesChanged();
    scheduleSave();
}

void Settings::setBubbleRounding(double r)
{
    r = std::clamp(r, 0.2, 1.25);
    if (qFuzzyCompare(m_bubbleRounding, r))
        return;
    m_bubbleRounding = r;
    Q_EMIT bubblesChanged();
    scheduleSave();
}

namespace {
constexpr const char *kLook[] = {"ownBubble", "otherBubble", "bubbleStyle", "bubbleTilt", "bubbleRounding",
                                 // (the own picture before the choice of background: setting it chooses it)
                                 "customBackground", "customTiled", "background", "backgroundOpacity"};
}

QVariantMap Settings::look() const
{
    QVariantMap out;
    for (const char *key : kLook)
        out.insert(QLatin1String(key), property(key));
    return out;
}

void Settings::setLook(const QVariantMap &look)
{
    for (const char *key : kLook)
        if (const auto it = look.constFind(QLatin1String(key)); it != look.constEnd())
            setProperty(key, *it);
    // a background that isn't there (from a skin's file)
    if (m_background != QLatin1String("none") && m_background != QLatin1String("custom") && !builtin(m_background))
        setBackground(QStringLiteral("none"));
}

void Settings::setAnimatedStickers(bool on)
{
    if (m_animatedStickers == on)
        return;
    m_animatedStickers = on;
    Q_EMIT animatedStickersChanged();
    scheduleSave();
}

bool Settings::setSelfAvatarFrom(const QString &path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage img = reader.read();
    if (img.isNull())
        return false;
    // the middle square, at most 256 px: drawn at avatar size, never bigger
    const int side = std::min(img.width(), img.height());
    img = img.copy((img.width() - side) / 2, (img.height() - side) / 2, side, side);
    if (side > 256)
        img = img.scaled(256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (!QDir().mkpath(dir))
        return false;
    // a new name each time: an image of the same name would come from the cache
    const QString file = dir + QStringLiteral("/self-avatar-%1.png").arg(QDateTime::currentMSecsSinceEpoch());
    if (!img.save(file, "PNG"))
        return false;
    const QString old = m_selfAvatar;
    m_selfAvatar = file;
    if (!old.isEmpty())
        QFile::remove(old);
    Q_EMIT selfAvatarChanged();
    scheduleSave();
    return true;
}

void Settings::clearSelfAvatar()
{
    if (m_selfAvatar.isEmpty())
        return;
    QFile::remove(m_selfAvatar);
    m_selfAvatar.clear();
    Q_EMIT selfAvatarChanged();
    scheduleSave();
}

double Settings::tiltFor(const QString &id, double width, double height) const
{
    if (m_bubbleTilt <= 0 || id.isEmpty() || width <= 0)
        return 0;
    // a hash of the id, spread evenly over -1..+1
    const quint32 h = qHash(id, 0x5eed);
    const double share = double(h % 20001) / 10000.0 - 1.0;
    // a tilted bubble's far corners rise by width·sin(angle): kept to about
    // two lines of text (or its own height, for a tall one), so a long
    // message leans a little and a short one as far as asked
    const double rise = std::max(chatPixelSize() * 2.5, height * 0.8);
    const double most = std::asin(std::min(1.0, rise / width)) * 180.0 / M_PI;
    return share * std::min(double(m_bubbleTilt), most);
}

double Settings::tiltRoom(double degrees, double width, double height)
{
    if (degrees == 0)
        return 0;
    const double a = std::abs(degrees) * M_PI / 180.0;
    return std::max(0.0, (width * std::sin(a) + height * std::cos(a) - height) / 2);
}

void Settings::setBubbleAvatars(int mode)
{
    mode = std::clamp(mode, 0, 2);
    if (m_bubbleAvatars == mode)
        return;
    m_bubbleAvatars = mode;
    Q_EMIT bubblesChanged();
    scheduleSave();
}

QVariantList Settings::backgrounds() const
{
    QVariantList out;
    out.append(QVariantMap{{QStringLiteral("id"), QStringLiteral("none")},
                           {QStringLiteral("name"), tr("None")},
                           {QStringLiteral("source"), QString()},
                           {QStringLiteral("tileWidth"), 0}});
    for (const auto &b : kBackgrounds)
        out.append(QVariantMap{{QStringLiteral("id"), QString::fromLatin1(b.id)},
                               {QStringLiteral("name"), tr(b.name)},
                               {QStringLiteral("source"), builtinSource(b)},
                               {QStringLiteral("tileWidth"), b.tileWidth}});
    return out;
}

QVariantList Settings::bubblePresets() const
{
    static const std::pair<const char *, const char *> presets[] = {
        {QT_TRANSLATE_NOOP("Settings", "Green"), "#d9fdd3"},
        {QT_TRANSLATE_NOOP("Settings", "Dark green"), "#005c4b"},
        {QT_TRANSLATE_NOOP("Settings", "Blue"), "#cfe6ff"},
        {QT_TRANSLATE_NOOP("Settings", "Navy"), "#1d4f91"},
        {QT_TRANSLATE_NOOP("Settings", "Lavender"), "#e6d9ff"},
        {QT_TRANSLATE_NOOP("Settings", "Plum"), "#4b2e6f"},
        {QT_TRANSLATE_NOOP("Settings", "Pink"), "#ffd9e8"},
        {QT_TRANSLATE_NOOP("Settings", "Peach"), "#ffe2c2"},
        {QT_TRANSLATE_NOOP("Settings", "Grey"), "#e9edef"},
        {QT_TRANSLATE_NOOP("Settings", "Charcoal"), "#2a3942"},
        {QT_TRANSLATE_NOOP("Settings", "White"), "#ffffff"},
        {QT_TRANSLATE_NOOP("Settings", "Black"), "#111b21"},
    };
    QVariantList out;
    for (const auto &[name, color] : presets)
        out.append(QVariantMap{{QStringLiteral("name"), tr(name)},
                               {QStringLiteral("color"), QColor(QLatin1String(color))}});
    return out;
}

QColor Settings::textOn(const QColor &bg) const
{
    return contrast(bg, Qt::black) >= contrast(bg, Qt::white) ? QColor(0x11, 0x1b, 0x21) : QColor(0xf5, 0xf7, 0xf8);
}

QColor Settings::dimTextOn(const QColor &bg) const
{
    QColor t = textOn(bg);
    t.setAlphaF(0.72);
    return t;
}

QColor Settings::linkOn(const QColor &bg, const QColor &themeLink) const
{
    if (contrast(bg, themeLink) >= 4.5)
        return themeLink;
    // the theme's link would vanish on this bubble: a link blue that won't
    return luminance(bg) > 0.4 ? QColor(0x0b, 0x57, 0xd0) : QColor(0x8a, 0xb4, 0xf8);
}
