#include "skins.h"

#include "skinscheme.h"

#include "settings.h"
#include "sounds.h"
#ifdef Q_OS_WIN
#include "windowsstyle.h"
#endif
#include "zip.h"

#ifdef Q_OS_ANDROID
#include "androidplatform.h"

#include <QGuiApplication>
#else
#include <QApplication>
#include <QStyle>
#endif
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QElapsedTimer>
#include <QImageReader>
#include <QBuffer>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleHints>
#ifdef Q_OS_ANDROID
#include <QFont>
#include <QPointer>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSet>
#include <QTimer>
#include <QWindow>
#include <QtQuick/private/qquickwindow_p.h>
#endif

#if !defined(Q_OS_WIN) && !defined(Q_OS_ANDROID)
#include <KIconLoader>
#endif

using namespace Qt::StringLiterals;
using namespace skinscheme;

namespace
{
// assets/skins/<id>.json, in this order
constexpr const char *kBuiltin[] = {"breeze-light", "breeze-dark", "midnight", "graphite", "forest", "sand", "lavender"};
// the names in them, to translate
[[maybe_unused]] constexpr const char *kNames[] = {
    QT_TRANSLATE_NOOP("Skins", "Midnight"), QT_TRANSLATE_NOOP("Skins", "Graphite"), QT_TRANSLATE_NOOP("Skins", "Forest"),
    QT_TRANSLATE_NOOP("Skins", "Sand"), QT_TRANSLATE_NOOP("Skins", "Lavender")};
constexpr int kMaxFiles = 40;
constexpr qint64 kMaxBytes = 40 * 1024 * 1024;

QSettings store()
{
    return QSettings(u"kmessaging"_s, u"settings"_s);
}

QString folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/skins"_s;
}

bool isBuiltin(const QString &id)
{
    return std::any_of(std::begin(kBuiltin), std::end(kBuiltin), [&id](const char *b) { return id == QLatin1String(b); });
}

QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
}

// what KColorScheme::createApplicationPalette does, closely enough, without
// KColorScheme (the Windows build has none)
QPalette paletteOf(const Skins::Scheme &s)
{
    const QColor bg = color(s, u"Window"_s, u"BackgroundNormal"_s);
    const QColor fg = color(s, u"Window"_s, u"ForegroundNormal"_s);
    const QColor base = color(s, u"View"_s, u"BackgroundNormal"_s), text = color(s, u"View"_s, u"ForegroundNormal"_s);
    const QColor button = color(s, u"Button"_s, u"BackgroundNormal"_s, bg);
    const QColor buttonText = color(s, u"Button"_s, u"ForegroundNormal"_s, fg);
    const QColor highlight = color(s, u"Selection"_s, u"BackgroundNormal"_s, color(s, u"View"_s, u"DecorationFocus"_s, QColor(61, 174, 233)));
    const QColor highlightText = color(s, u"Selection"_s, u"ForegroundNormal"_s, isDark(highlight) ? Qt::white : Qt::black);
    const bool dark = isDark(bg);
    QPalette p;
    for (const auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
        const double off = group == QPalette::Disabled ? 0.55 : 0;
        p.setColor(group, QPalette::Window, bg);
        p.setColor(group, QPalette::WindowText, blend(fg, bg, off));
        p.setColor(group, QPalette::Base, base);
        p.setColor(group, QPalette::AlternateBase, color(s, u"View"_s, u"BackgroundAlternate"_s, base));
        p.setColor(group, QPalette::Text, blend(text, base, off));
        p.setColor(group, QPalette::PlaceholderText, color(s, u"View"_s, u"ForegroundInactive"_s, blend(text, base, 0.4)));
        p.setColor(group, QPalette::Button, button);
        p.setColor(group, QPalette::ButtonText, blend(buttonText, button, off));
        p.setColor(group, QPalette::BrightText, highlightText);
        p.setColor(group, QPalette::Highlight, group == QPalette::Disabled ? blend(highlight, bg, 0.5) : highlight);
        p.setColor(group, QPalette::HighlightedText, highlightText);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        p.setColor(group, QPalette::Accent, group == QPalette::Disabled ? blend(highlight, bg, 0.5) : highlight);
#endif
        p.setColor(group, QPalette::ToolTipBase, color(s, u"Tooltip"_s, u"BackgroundNormal"_s, bg));
        p.setColor(group, QPalette::ToolTipText, color(s, u"Tooltip"_s, u"ForegroundNormal"_s, fg));
        p.setColor(group, QPalette::Link, color(s, u"View"_s, u"ForegroundLink"_s, highlight));
        p.setColor(group, QPalette::LinkVisited, color(s, u"View"_s, u"ForegroundVisited"_s, highlight));
        // the edges of raised and sunken things
        p.setColor(group, QPalette::Light, blend(button, Qt::white, dark ? 0.12 : 0.6));
        p.setColor(group, QPalette::Midlight, blend(button, Qt::white, dark ? 0.06 : 0.3));
        p.setColor(group, QPalette::Mid, blend(button, Qt::black, dark ? 0.25 : 0.15));
        p.setColor(group, QPalette::Dark, blend(button, Qt::black, dark ? 0.4 : 0.3));
        p.setColor(group, QPalette::Shadow, blend(bg, Qt::black, 0.7));
    }
    return p;
}

// a name as an id and a folder: letters, digits and dashes
QString slug(const QString &name)
{
    QString s = name.normalized(QString::NormalizationForm_KD).toLower();
    s.replace(u'ł', u'l');
    s.remove(QRegularExpression(u"\\p{M}"_s));
    s.replace(QRegularExpression(u"[^a-z0-9]+"_s), u"-"_s);
    s.remove(QRegularExpression(u"^-+|-+$"_s));
    return s.left(48);
}

// a file a skin may bring, by its name
bool fileOk(const QString &name)
{
    static const QRegularExpression ok(u"^[\\p{L}\\p{N}_][\\p{L}\\p{N} ._()-]{0,79}\\.(json|colors|png|jpe?g|webp|ogg|opus|oga|mp3|wav|flac|m4a|txt|md)$"_s,
                                       QRegularExpression::CaseInsensitiveOption);
    return ok.match(name).hasMatch();
}

bool pictureOk(const QByteArray &data)
{
    QBuffer b;
    b.setData(data);
    b.open(QIODevice::ReadOnly);
    QImageReader r(&b);
    const QSize s = r.size();
    return r.canRead() && s.isValid() && s.width() <= 8192 && s.height() <= 8192;
}
}

Skins *Skins::s_instance = nullptr;

Skins *Skins::create(QQmlEngine *, QJSEngine *)
{
    // main.cpp makes the one there is, before the first window
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

Skins::Skins(QObject *parent)
    : QObject(parent)
{
    s_instance = this;
#ifndef Q_OS_ANDROID
    m_systemStyle = QApplication::style()->name();
#endif
#ifdef Q_OS_ANDROID
    // (what "the system's colours" are here, as applyColors has them)
    m_systemPalette = paletteOf(load(QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark ? u"breeze-dark"_s : u"breeze-light"_s).scheme);
#else
    m_systemPalette = QGuiApplication::palette();
#endif
    QSettings s = store();
    s.beginGroup(u"skin"_s);
    m_active = s.value(u"active"_s).toString();
    m_before = s.value(u"before"_s).toMap();
    Skin skin;
    if (!m_active.isEmpty()) {
        skin = load(m_active);
        if (!skin.isValid())   // its folder is gone; the rest of the look stays
            m_active.clear();
    }
    applyColors(skin);
#ifdef Q_OS_ANDROID
    qApp->installEventFilter(this);
#endif
    if (skin.isValid()) {
        const QString sound = skin.json.value(u"sound"_s).toString();
        if (sound.contains(u'.'))
            Sounds::instance()->setSkinSound(skin.dir + u'/' + sound);
    }
    // the system's light or dark mode changed
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (m_active.isEmpty())
#ifdef Q_OS_ANDROID
            applyColors(Skin());
#else
            pickIcons(false, false);
#endif
    });
}

Skins::~Skins()
{
    s_instance = nullptr;
}

bool Skins::fail(const QString &why)
{
    m_error = why;
    Q_EMIT errorChanged();
    return false;
}

Skins::Scheme Skins::schemeOf(const QJsonObject &json, const QByteArray &colorsFile)
{
    const QJsonValue v = json.value(u"colors"_s);
    Scheme s = v.isObject() ? fromFew(v.toObject()) : parseColorsFile(colorsFile);
    for (const QString &set : {u"Window"_s, u"View"_s})
        if (!color(s, set, u"BackgroundNormal"_s).isValid() || !color(s, set, u"ForegroundNormal"_s).isValid())
            return {};
    return s;
}

Skins::Skin Skins::load(const QString &id) const
{
    Skin k;
    const bool builtin = isBuiltin(id);
    if (!builtin && (id.isEmpty() || slug(id) != id))
        return k;
    k.dir = builtin ? u":/skins"_s : folder() + u'/' + id;
    k.json = QJsonDocument::fromJson(readFile(k.dir + (builtin ? u'/' + id + u".json"_s : u"/skin.json"_s))).object();
    const QJsonValue colors = k.json.value(u"colors"_s);
    QByteArray file;
    if (colors.isString() && fileOk(colors.toString()))
        file = readFile(k.dir + u'/' + colors.toString());
    k.scheme = schemeOf(k.json, file);
    if (!k.scheme.isEmpty())
        k.id = id;
    return k;
}

QVariantList Skins::skins() const
{
    QStringList ids;
    for (const char *b : kBuiltin)
        ids.append(QLatin1String(b));
    ids += QDir(folder()).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    const QPalette system = m_active.isEmpty() && !m_previewing ? QGuiApplication::palette() : m_systemPalette;
    const QColor base = system.color(QPalette::Active, QPalette::Base), highlight = system.color(QPalette::Active, QPalette::Highlight);
    QVariantList out{QVariantMap{
        {u"id"_s, QString()},
        {u"name"_s, tr("System")},
        {u"author"_s, QString()},
        {u"version"_s, QString()},
        {u"description"_s, QString()},
        {u"builtin"_s, true},
        {u"window"_s, system.color(QPalette::Active, QPalette::Window)},
        {u"view"_s, base},
        {u"text"_s, system.color(QPalette::Active, QPalette::Text)},
        {u"accent"_s, highlight},
        {u"own"_s, blend(system.color(QPalette::Active, QPalette::Window), highlight, 0.28)},
        {u"other"_s, system.color(QPalette::Active, QPalette::AlternateBase)},
    }};
    for (const QString &id : std::as_const(ids)) {
        const Skin k = load(id);
        if (!k.isValid())
            continue;
        const QJsonObject bubbles = k.json.value(u"bubbles"_s).toObject();
        const QColor window = color(k.scheme, u"Window"_s, u"BackgroundNormal"_s);
        const QColor view = color(k.scheme, u"View"_s, u"BackgroundNormal"_s);
        const QColor accent = color(k.scheme, u"Selection"_s, u"BackgroundNormal"_s, color(k.scheme, u"View"_s, u"DecorationFocus"_s, QColor(61, 174, 233)));
        const QColor own = QColor::fromString(bubbles.value(u"own"_s).toString());
        const QColor other = QColor::fromString(bubbles.value(u"other"_s).toString());
        out.append(QVariantMap{
            {u"id"_s, id},
            {u"name"_s, isBuiltin(id) ? tr(k.json.value(u"name"_s).toString().toUtf8().constData())
                                      : k.json.value(u"name"_s).toString(id).left(60)},
            {u"author"_s, k.json.value(u"author"_s).toString().left(80)},
            {u"version"_s, k.json.value(u"version"_s).toString().left(20)},
            {u"description"_s, k.json.value(u"description"_s).toString().left(400)},
            {u"builtin"_s, isBuiltin(id)},
            {u"window"_s, window},
            {u"view"_s, view},
            {u"text"_s, color(k.scheme, u"View"_s, u"ForegroundNormal"_s)},
            {u"accent"_s, accent},
            {u"own"_s, own.isValid() ? own : blend(window, accent, 0.28)},
            {u"other"_s, other.isValid() ? other : color(k.scheme, u"Window"_s, u"BackgroundAlternate"_s, blend(window, accent, 0.05))},
        });
    }
    return out;
}

#ifdef Q_OS_ANDROID
bool Skins::eventFilter(QObject *of, QEvent *e)
{
    if (e->type() == QEvent::Show && of->isWindowType())
        dress(static_cast<QWindow *>(of));
    if (e->type() == QEvent::ApplicationFontChange && of == qApp)
        for (QWindow *w : QGuiApplication::topLevelWindows())
            dress(w);
    return QObject::eventFilter(of, e);
}

void Skins::dress(QWindow *window)
{
    auto *quick = qobject_cast<QQuickWindow *>(window);
    if (!quick)
        return;
    // one size of text for everything in it: Material's controls have sizes
    // of their own, which don't follow the system's
    QQmlProperty::write(window, u"font.pointSize"_s, QGuiApplication::font().pointSizeF());
    // at once: written role by role, as QML would, each of them went through
    // everything in the window. (Set anew, or the window would not count them
    // as its own)
    const QPalette app = QGuiApplication::palette();
    QPalette p;
    for (const auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled})
        for (int role = 0; role < QPalette::NColorRoles; ++role)
            if (role != QPalette::NoRole)
                p.setColor(group, QPalette::ColorRole(role), app.color(group, QPalette::ColorRole(role)));
    QQuickWindowPrivate::get(quick)->palette()->fromQPalette(p);
}
#endif

#ifdef Q_OS_ANDROID
namespace
{
// the pictures the controls draw their icons with keep the file they found
// for the name: looked for again, in the theme that is now on
void findIcons(QObject *of, QSet<QObject *> &seen, QList<QPointer<QQuickItem>> &found)
{
    if (!of || seen.contains(of))
        return;
    seen.insert(of);
    // (the two trees differ: a list's rows are in one, a closed menu's
    // entries in the other)
    if (auto *item = qobject_cast<QQuickItem *>(of)) {
        if (of->inherits("QQuickIconImage"))
            found.append(item);
        for (QQuickItem *child : item->childItems())
            findIcons(child, seen, found);
    }
    for (QObject *child : of->children())
        findIcons(child, seen, found);
}

void renewIcon(QQuickItem *icon)
{
    const QVariant name = icon->property("name");
    if (name.toString().isEmpty())
        return;
    icon->setProperty("name", QString());
    icon->setProperty("name", name);
}

// those not in sight, a few at a time between the frames
void renewRest(QList<QPointer<QQuickItem>> rest)
{
    QElapsedTimer t;
    t.start();
    while (!rest.isEmpty() && t.elapsed() < 6)
        if (QQuickItem *icon = rest.takeLast())
            renewIcon(icon);
    if (!rest.isEmpty())
        QTimer::singleShot(10, qApp, [rest] { renewRest(rest); });
}
}
#endif

void Skins::pickIcons(bool skinned, bool dark)
{
#ifdef Q_OS_ANDROID
    // (called after every change of the palette)
    for (QWindow *w : QGuiApplication::topLevelWindows())
        dress(w);
    Q_EMIT painted();
    AndroidPlatform::colorBars(QGuiApplication::palette().window().color());
#endif
    // the app's own icons on every desktop (assets/icons, built in under
    // :/icons), with light or dark lines after the colours
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    const bool systemDark = scheme == Qt::ColorScheme::Dark
        || (scheme == Qt::ColorScheme::Unknown && isDark(QGuiApplication::palette().window().color()));
    const QString icons = (skinned ? dark : systemDark) ? u"kmessaging-dark"_s : u"kmessaging-light"_s;
    [[maybe_unused]] const bool others = QIcon::themeName() != icons;
    QIcon::setThemeName(icons);
#if !defined(Q_OS_WIN) && !defined(Q_OS_ANDROID)
    // KDE's icon loader, which draws Kirigami's icons, asks for the theme's
    // name once, on Plasma before we are here
    KIconLoader::global()->newIconLoader();
#endif
#ifdef Q_OS_ANDROID
    if (others) {
        QSet<QObject *> seen;
        QList<QPointer<QQuickItem>> icons, rest;
        for (QWindow *w : QGuiApplication::topLevelWindows()) {
            if (auto *q = qobject_cast<QQuickWindow *>(w))
                findIcons(q->contentItem(), seen, icons);
            findIcons(w, seen, icons);
        }
        for (const QPointer<QQuickItem> &icon : std::as_const(icons)) {
            if (icon->isVisible() && icon->window() && icon->window()->isVisible())
                renewIcon(icon);
            else
                rest.append(icon);
        }
        renewRest(rest);
    }
    // the bars' colour lays the window out again, and Android may show an
    // older picture of it: drawn once more after that
    QTimer::singleShot(250, this, [] {
        for (QWindow *w : QGuiApplication::topLevelWindows())
            if (auto *q = qobject_cast<QQuickWindow *>(w))
                q->update();
    });
#endif
}

void Skins::applyColors(const Skin &skin)
{
    // KColorScheme (Kirigami's colours on Linux) reads the file this names;
    // Plasma passes it on for the window's title bar too
    constexpr const char *kPath = "KDE_COLOR_SCHEME_PATH";
    if (!skin.isValid()) {
        if (qApp->property(kPath).isValid())
            qApp->setProperty(kPath, QVariant());
#ifdef Q_OS_WIN
        QGuiApplication::styleHints()->unsetColorScheme();
        if (!dynamic_cast<WindowsStyle *>(QApplication::style()))
            QApplication::setStyle(new WindowsStyle(m_systemStyle));
#endif
#ifdef Q_OS_ANDROID
        // the phone's own palette is not made for Qt's controls: Breeze's,
        // light or dark as the phone is
        const bool dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
        QGuiApplication::setPalette(paletteOf(load(dark ? u"breeze-dark"_s : u"breeze-light"_s).scheme));
#else
        QApplication::setPalette(QPalette());
#endif
        pickIcons(false, false);
        return;
    }
    const bool dark = isDark(color(skin.scheme, u"Window"_s, u"BackgroundNormal"_s));
#ifdef Q_OS_ANDROID
#elif !defined(Q_OS_WIN)
    // under a name of its content: an open one is not read again
    const QByteArray text = writeColorsFile(skin.scheme, skin.json.value(u"name"_s).toString(skin.id));
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/skin-colors"_s;
    const QString name = skin.id + u'-' + QString::fromLatin1(QCryptographicHash::hash(text, QCryptographicHash::Sha1).toHex().left(10)) + u".colors"_s;
    QDir().mkpath(dir);
    const QStringList old = QDir(dir).entryList({u"*.colors"_s}, QDir::Files);
    if (QFile::exists(dir + u'/' + name) || writeFile(dir + u'/' + name, text))
        qApp->setProperty(kPath, QString(dir + u'/' + name));
    for (const QString &f : old)
        if (f != name)
            QFile::remove(dir + u'/' + f);
#else
    // the title bar and Windows' own dialogs
    QGuiApplication::styleHints()->setColorScheme(dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
    // Windows' own look of buttons and fields has its colours fixed (white
    // buttons under a dark skin's white text): Qt's Fusion takes the palette's
    if (QApplication::style()->name().compare(u"fusion"_s, Qt::CaseInsensitive) != 0)
        QApplication::setStyle(u"Fusion"_s);
#endif
    QGuiApplication::setPalette(paletteOf(skin.scheme));
    pickIcons(true, dark);
}

void Skins::applyLook(const Skin &skin)
{
    QVariantMap look = m_before.value(u"look"_s).toMap();
    QString sound = m_before.value(u"sound"_s).toString();
    QString skinSound;
    if (skin.isValid()) {
        const QJsonObject &j = skin.json;
        if (j.value(u"bubbles"_s).isObject()) {
            const QJsonObject b = j.value(u"bubbles"_s).toObject();
            look[u"ownBubble"_s] = QColor::fromString(b.value(u"own"_s).toString());
            look[u"otherBubble"_s] = QColor::fromString(b.value(u"other"_s).toString());
            if (b.contains(u"style"_s))
                look[u"bubbleStyle"_s] = b.value(u"style"_s).toString() == u"3d"_s ? 1 : 0;
            if (b.contains(u"rounding"_s))
                look[u"bubbleRounding"_s] = b.value(u"rounding"_s).toDouble();
            if (b.contains(u"tilt"_s))
                look[u"bubbleTilt"_s] = b.value(u"tilt"_s).toInt();
        }
        if (j.value(u"background"_s).isObject()) {
            const QJsonObject b = j.value(u"background"_s).toObject();
            const QString image = b.value(u"image"_s).toString();
            if (!image.isEmpty() && fileOk(image) && !skin.dir.startsWith(u':')) {
                look[u"background"_s] = u"custom"_s;
                look[u"customBackground"_s] = QString(skin.dir + u'/' + image);
                look[u"customTiled"_s] = b.value(u"tile"_s).toBool(false);
            } else {
                look[u"background"_s] = b.value(u"builtin"_s).toString(u"none"_s);
            }
            look[u"backgroundOpacity"_s] = b.value(u"opacity"_s).toDouble(1.0);
        }
        if (const QString s = j.value(u"sound"_s).toString(); s.contains(u'.') && fileOk(s)) {
            skinSound = skin.dir + u'/' + s;
            sound = u"skin"_s;
        } else if (!s.isEmpty() && !Sounds::instance()->source(u"builtin:"_s + s).isEmpty()) {
            sound = u"builtin:"_s + s;
        }
    }
    if (Settings *s = Settings::instance(); s && !look.isEmpty())
        s->setLook(look);
    Sounds::instance()->setSkinSound(skinSound);
    if (!sound.isEmpty())
        Sounds::instance()->setSound(sound);
}

void Skins::setActive(const QString &id)
{
    endPreview();
    Skin skin;
    if (!id.isEmpty()) {
        skin = load(id);
        if (!skin.isValid())
            return;
    } else if (m_active.isEmpty()) {
        return;
    }
    if (m_active.isEmpty())
        m_systemPalette = QGuiApplication::palette();
    if (m_active.isEmpty() && Settings::instance())
        m_before = {{u"look"_s, Settings::instance()->look()}, {u"sound"_s, Sounds::instance()->sound()}};
    m_active = id;
    applyColors(skin);
    applyLook(skin);
    if (id.isEmpty())
        m_before.clear();
    QSettings s = store();
    s.beginGroup(u"skin"_s);
    s.setValue(u"active"_s, m_active);
    s.setValue(u"before"_s, m_before);
    Q_EMIT changed();
}

QString Skins::install(const QString &path)
{
    const auto no = [this](const QString &why) {
        fail(why);
        return QString();
    };
    fail({});
    if (const QFileInfo f(path); !f.isFile() || f.size() > kMaxBytes)
        return no(f.isFile() ? tr("That file is too big for a skin.") : tr("That file can't be read."));
    const QByteArray data = readFile(path);
    QList<zip::Entry> files;
    QJsonObject json;
    if (data.startsWith("PK")) {
        const auto all = zip::read(data, kMaxFiles, kMaxBytes);
        if (!all)
            return no(tr("That file is damaged or holds too much."));
        // everything may sit in one folder, as when a folder was packed
        QString prefix;
        for (const zip::Entry &e : *all)
            if (e.name == u"skin.json"_s || (e.name.endsWith(u"/skin.json"_s) && e.name.count(u'/') == 1)) {
                prefix = e.name.chopped(9);
                json = QJsonDocument::fromJson(e.data).object();
                break;
            }
        if (json.isEmpty())
            return no(tr("There is no readable skin.json in that file: it isn't a Kmessaging skin."));
        for (const zip::Entry &e : *all)
            if (e.name.startsWith(prefix) && fileOk(e.name.mid(prefix.size())))
                files.append({e.name.mid(prefix.size()), e.data});
    } else {
        // a KDE colour scheme by itself
        QString name = QFileInfo(path).completeBaseName();
        static const QRegularExpression nameLine(u"^Name=(.+)$"_s, QRegularExpression::MultilineOption);
        if (const auto m = nameLine.match(QString::fromUtf8(data)); m.hasMatch())
            name = m.captured(1).trimmed();
        json = {{u"format"_s, 1}, {u"name"_s, name}, {u"colors"_s, u"scheme.colors"_s}};
        files = {{u"skin.json"_s, QJsonDocument(json).toJson()}, {u"scheme.colors"_s, data}};
    }
    if (json.value(u"format"_s).toInt() > 1)
        return no(tr("This skin is for a newer version of Kmessaging."));

    // what it names has to be there and be what it says
    const auto file = [&files](const QString &name) -> const zip::Entry * {
        for (const zip::Entry &e : std::as_const(files))
            if (e.name == name)
                return &e;
        return nullptr;
    };
    const QString colors = json.value(u"colors"_s).toString();
    const zip::Entry *scheme = colors.isEmpty() ? nullptr : file(colors);
    if (schemeOf(json, scheme ? scheme->data : QByteArray()).isEmpty())
        return no(tr("There are no usable colours in that file."));
    if (const QString image = json.value(u"background"_s).toObject().value(u"image"_s).toString(); !image.isEmpty()) {
        const zip::Entry *e = file(image);
        if (!e || !pictureOk(e->data))
            return no(tr("The skin's background picture is missing or can't be read."));
    }
    if (const QString s = json.value(u"sound"_s).toString(); s.contains(u'.') && !file(s))
        return no(tr("The skin's sound file is missing."));

    QString id = slug(json.value(u"id"_s).toString());
    if (id.isEmpty())
        id = slug(json.value(u"name"_s).toString());
    if (id.isEmpty())
        id = u"skin-"_s + QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex().left(8));
    if (isBuiltin(id))
        id += u"-2"_s;

    return place(id, files) ? id : QString();
}

bool Skins::place(const QString &id, const QList<zip::Entry> &files)
{
    // beside, then in place of an older one
    const bool worn = m_active == id;
    const QString dir = folder() + u'/' + id, fresh = folder() + u"/.new"_s;
    QDir(fresh).removeRecursively();
    bool ok = QDir().mkpath(fresh);
    for (const zip::Entry &e : std::as_const(files))
        ok = ok && writeFile(fresh + u'/' + e.name, e.data);
    ok = ok && (!QFileInfo::exists(dir) || QDir(dir).removeRecursively()) && QDir().rename(fresh, dir);
    if (!ok) {
        QDir(fresh).removeRecursively();
        return fail(tr("The skin couldn't be saved in %1.").arg(QDir::toNativeSeparators(folder())));
    }
    if (worn)
        setActive(id);
    else
        Q_EMIT changed();
    return true;
}

// ---------------------------------------------------------------- the editor

QVariantMap Skins::draftOf(const QString &id) const
{
    Skin skin = load(id);
    QJsonObject colors, bubbles;
    if (skin.isValid()) {
        bubbles = skin.json.value(u"bubbles"_s).toObject();
        // those it leaves to be worked out stay so; a .colors file has all
        colors = skin.json.value(u"colors"_s).isObject() ? skin.json.value(u"colors"_s).toObject() : few(skin.scheme);
    } else {
        const QPalette p = m_active.isEmpty() && !m_previewing ? QGuiApplication::palette() : m_systemPalette;
        const auto hex = [&p](QPalette::ColorRole r) { return p.color(QPalette::Active, r).name(); };
        colors = {{u"window"_s, hex(QPalette::Window)}, {u"view"_s, hex(QPalette::Base)},
                  {u"text"_s, hex(QPalette::Text)}, {u"accent"_s, hex(QPalette::Highlight)}};
    }
    QVariantMap out;
    for (const QString &n : names()) {
        const QColor c = QColor::fromString(colors.value(n).toString());
        out[n] = c.isValid() ? c.name() : QString();
    }
    for (const auto &[key, name] : {std::pair(u"own"_s, u"ownBubble"_s), std::pair(u"other"_s, u"otherBubble"_s)}) {
        const QColor c = QColor::fromString(bubbles.value(key).toString());
        out[name] = c.isValid() ? c.name() : QString();
    }
    const Settings *now = Settings::instance();
    out[u"style"_s] = bubbles.contains(u"style"_s) ? int(bubbles.value(u"style"_s).toString() == u"3d"_s)
                                                  : now ? now->bubbleStyle() : 0;
    out[u"rounding"_s] = bubbles.contains(u"rounding"_s) ? bubbles.value(u"rounding"_s).toDouble()
                                                        : now ? now->bubbleRounding() : 1.25;
    return out;
}

QJsonObject Skins::jsonOf(const QVariantMap &draft)
{
    QJsonObject colors, bubbles;
    for (const QString &n : names())
        if (const QColor c = QColor::fromString(draft.value(n).toString()); c.isValid())
            colors[n] = c.name();
    // (no colour: "", the scheme's)
    for (const auto &[key, name] : {std::pair(u"own"_s, u"ownBubble"_s), std::pair(u"other"_s, u"otherBubble"_s)}) {
        const QColor c = QColor::fromString(draft.value(name).toString());
        bubbles[key] = c.isValid() ? c.name() : QString();
    }
    bubbles[u"style"_s] = draft.value(u"style"_s).toInt() == 1 ? u"3d"_s : u"flat"_s;
    bubbles[u"rounding"_s] = std::clamp(draft.value(u"rounding"_s, 1.25).toDouble(), 0.2, 1.25);
    return {{u"format"_s, 1}, {u"colors"_s, colors}, {u"bubbles"_s, bubbles}};
}

QVariantMap Skins::colorsOf(const QVariantMap &draft) const
{
    const Scheme s = fromFew(jsonOf(draft).value(u"colors"_s).toObject());
    QVariantMap out;
    if (s.isEmpty())
        return out;
    const QJsonObject all = few(s);
    for (const QString &n : names())
        out[n] = QColor(all.value(n).toString());
    const QColor own = QColor::fromString(draft.value(u"ownBubble"_s).toString());
    const QColor other = QColor::fromString(draft.value(u"otherBubble"_s).toString());
    out[u"ownBubble"_s] = own.isValid() ? own : ownBubble(s);
    out[u"otherBubble"_s] = other.isValid() ? other : otherBubble(s);
    const auto c = [&out](const QString &n) { return out.value(n).value<QColor>(); };
    out[u"readable"_s] = std::min({contrast(c(u"text"_s), c(u"window"_s)), contrast(c(u"text"_s), c(u"view"_s)),
                                   contrast(c(u"text"_s), c(u"button"_s))});
    out[u"accentReadable"_s] = contrast(c(u"accentText"_s), c(u"accent"_s));
    return out;
}

void Skins::preview(const QVariantMap &draft)
{
    Skin skin;
    skin.json = jsonOf(draft);
    skin.scheme = schemeOf(skin.json, {});
    Settings *settings = Settings::instance();
    if (skin.scheme.isEmpty() || !settings)
        return;
    skin.id = u"preview"_s;
    if (!m_previewing) {
        if (m_active.isEmpty())
            m_systemPalette = QGuiApplication::palette();
        // nothing of a preview reaches the settings file
        settings->holdSaving(true);
        m_lookBefore = settings->look();
        m_previewing = true;
    }
    applyColors(skin);
    settings->setLook({{u"ownBubble"_s, QColor::fromString(draft.value(u"ownBubble"_s).toString())},
                       {u"otherBubble"_s, QColor::fromString(draft.value(u"otherBubble"_s).toString())},
                       {u"bubbleStyle"_s, draft.value(u"style"_s).toInt()},
                       {u"bubbleRounding"_s, draft.value(u"rounding"_s, 1.25).toDouble()}});
}

void Skins::endPreview()
{
    if (!m_previewing)
        return;
    m_previewing = false;
    applyColors(m_active.isEmpty() ? Skin() : load(m_active));
    if (Settings *settings = Settings::instance()) {
        settings->setLook(m_lookBefore);
        settings->holdSaving(false);
    }
    m_lookBefore.clear();
}

QString Skins::saveDraft(const QString &nameIn, const QVariantMap &draft, const QString &base, bool replace)
{
    const auto no = [this](const QString &why) {
        fail(why);
        return QString();
    };
    fail({});
    const QString name = nameIn.simplified().left(60);
    if (name.isEmpty())
        return no(tr("Give the skin a name."));
    QString id = slug(name);
    if (id.isEmpty())
        id = u"skin-"_s + QString::fromLatin1(QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha1).toHex().left(8));
    if (isBuiltin(id) || (QFileInfo::exists(folder() + u'/' + id) && !(replace && id == base)))
        return no(tr("There is a skin with this name already. Choose another one."));

    QJsonObject json = jsonOf(draft);
    if (schemeOf(json, {}).isEmpty())
        return no(tr("There are no usable colours in that skin."));
    json[u"name"_s] = name;
    json[u"version"_s] = u"1.0"_s;
    // what the editor doesn't change comes along from the skin it began with
    QList<zip::Entry> files;
    if (const Skin from = load(base); from.isValid()) {
        const bool ownFiles = !from.dir.startsWith(u':');
        const QJsonObject background = from.json.value(u"background"_s).toObject();
        const QString image = background.value(u"image"_s).toString(), sound = from.json.value(u"sound"_s).toString();
        const auto take = [&](const QString &file) {
            const QByteArray data = ownFiles && fileOk(file) ? readFile(from.dir + u'/' + file) : QByteArray();
            if (data.isEmpty())
                return false;
            files.append({file, data});
            return true;
        };
        if (!background.isEmpty() && (image.isEmpty() || take(image)))
            json[u"background"_s] = background;
        if (!sound.isEmpty() && (!sound.contains(u'.') || take(sound)))
            json[u"sound"_s] = sound;
        if (const QJsonObject b = from.json.value(u"bubbles"_s).toObject(); b.contains(u"tilt"_s)) {
            QJsonObject bubbles = json.value(u"bubbles"_s).toObject();
            bubbles[u"tilt"_s] = b.value(u"tilt"_s);
            json[u"bubbles"_s] = bubbles;
        }
        if (replace)
            for (const QString &key : {u"author"_s, u"description"_s})
                if (from.json.contains(key))
                    json[key] = from.json.value(key);
    }
    files.prepend({u"skin.json"_s, QJsonDocument(json).toJson()});
    endPreview();
    return place(id, files) ? id : QString();
}

void Skins::remove(const QString &id)
{
    if (isBuiltin(id) || slug(id) != id || id.isEmpty())
        return;
    if (m_active == id)
        setActive({});
    QDir(folder() + u'/' + id).removeRecursively();
    Q_EMIT changed();
}

bool Skins::exportCurrent(const QString &path, const QString &name)
{
    fail({});
    const Skin skin = m_active.isEmpty() ? Skin() : load(m_active);
    Scheme scheme = skin.scheme;
    if (scheme.isEmpty()) {
        // the system's colours, as Qt has them
        const QPalette p = QGuiApplication::palette();
        const auto hex = [&p](QPalette::ColorRole r) { return p.color(QPalette::Active, r).name(); };
        scheme = fromFew({{u"window"_s, hex(QPalette::Window)}, {u"view"_s, hex(QPalette::Base)}, {u"text"_s, hex(QPalette::Text)},
                          {u"button"_s, hex(QPalette::Button)}, {u"accent"_s, hex(QPalette::Highlight)},
                          {u"accentText"_s, hex(QPalette::HighlightedText)}, {u"link"_s, hex(QPalette::Link)}});
    }
    QList<zip::Entry> files;
    QJsonObject json{{u"format"_s, 1}, {u"name"_s, name}, {u"version"_s, u"1.0"_s}, {u"colors"_s, u"scheme.colors"_s}};
    files.append({u"scheme.colors"_s, writeColorsFile(scheme, name)});

    const QVariantMap look = Settings::instance()->look();
    const auto hexOf = [&look](const QString &key) {
        const QColor c = look.value(key).value<QColor>();
        return c.isValid() ? c.name() : QString();
    };
    json[u"bubbles"_s] = QJsonObject{{u"own"_s, hexOf(u"ownBubble"_s)}, {u"other"_s, hexOf(u"otherBubble"_s)},
                                     {u"style"_s, look.value(u"bubbleStyle"_s).toInt() == 1 ? u"3d"_s : u"flat"_s},
                                     {u"rounding"_s, look.value(u"bubbleRounding"_s).toDouble()},
                                     {u"tilt"_s, look.value(u"bubbleTilt"_s).toInt()}};
    QJsonObject background{{u"opacity"_s, look.value(u"backgroundOpacity"_s).toDouble()}};
    const QString bg = look.value(u"background"_s).toString();
    if (bg == u"custom"_s) {
        const QString file = look.value(u"customBackground"_s).toString();
        QByteArray data = readFile(file);
        QString ext = QFileInfo(file).suffix().toLower();
        if (!fileOk(u"a."_s + ext) || !pictureOk(data)) {
            // a format skins don't take (AVIF): as WebP
            QImageReader r(file);
            r.setAutoTransform(true);
            QBuffer b(&data);
            data.clear();
            b.open(QIODevice::WriteOnly);
            if (!r.read().save(&b, "WEBP", 90))
                return fail(tr("The background picture can't be read."));
            ext = u"webp"_s;
        }
        files.append({u"background."_s + ext, data});
        background[u"image"_s] = QString(u"background."_s + ext);
        background[u"tile"_s] = look.value(u"customTiled"_s).toBool();
    } else {
        background[u"builtin"_s] = bg;
    }
    json[u"background"_s] = background;

    const QString sound = Sounds::instance()->sound();
    if (sound.startsWith(u"builtin:"_s)) {
        json[u"sound"_s] = sound.mid(8);
    } else if (const QUrl u = Sounds::instance()->source(sound); u.isLocalFile()) {
        const QString file = u"message."_s + QFileInfo(u.toLocalFile()).suffix().toLower();
        if (fileOk(file)) {
            files.append({file, readFile(u.toLocalFile())});
            json[u"sound"_s] = file;
        }
    }
    files.prepend({u"skin.json"_s, QJsonDocument(json).toJson()});
    qint64 total = 0;
    for (const zip::Entry &e : std::as_const(files))
        total += e.data.size();
    if (total > kMaxBytes)
        return fail(tr("The background picture is too big for a skin."));
    if (!writeFile(path, zip::write(files)))
        return fail(tr("The skin couldn't be saved in %1.").arg(QDir::toNativeSeparators(QFileInfo(path).absolutePath())));
    return true;
}
