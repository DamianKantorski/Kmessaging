#include "skins.h"

#include "settings.h"
#include "sounds.h"
#include "zip.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QImageReader>
#include <QBuffer>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleHints>

using namespace Qt::StringLiterals;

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

// "61,174,233" or "#3daee9"
QColor parseColor(const QString &v)
{
    if (v.startsWith(u'#'))
        return QColor::fromString(v);
    const QStringList p = v.split(u',');
    if (p.size() < 3)
        return {};
    int n[3];
    for (int i = 0; i < 3; ++i) {
        bool ok = false;
        n[i] = p.at(i).trimmed().toInt(&ok);
        if (!ok || n[i] < 0 || n[i] > 255)
            return {};
    }
    return QColor(n[0], n[1], n[2]);
}

QString toText(const QColor &c)
{
    return u"%1,%2,%3"_s.arg(c.red()).arg(c.green()).arg(c.blue());
}

QColor blend(const QColor &a, const QColor &b, double t)
{
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t));
}

bool isDark(const QColor &c)
{
    return qGray(c.rgb()) < 128;
}

QColor color(const Skins::Scheme &s, const QString &set, const QString &key, const QColor &otherwise = {})
{
    const QColor c = parseColor(s.value(u"Colors:"_s + set).value(key));
    return c.isValid() ? c : otherwise;
}

// only what makes up a colour scheme, only with colours and numbers in it:
// the file goes to KConfig, where other values could mean more
Skins::Scheme parseColorsFile(const QByteArray &data)
{
    static const QRegularExpression groupOk(
        u"^(Colors:(View|Window|Button|Selection|Tooltip|Complementary|Header)|Colors:Header\\]\\[Inactive|ColorEffects:(Disabled|Inactive)|WM)$"_s);
    static const QRegularExpression keyOk(u"^[A-Za-z]{1,40}$"_s);
    static const QRegularExpression valueOk(u"^([0-9]{1,3}( ?, ?[0-9]{1,3}){2,3}|#[0-9A-Fa-f]{6}|-?[0-9]{1,4}(\\.[0-9]{1,6})?|true|false)$"_s);
    Skins::Scheme out;
    QString group;
    const auto lines = QString::fromUtf8(data).split(u'\n');
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.startsWith(u'[') && line.endsWith(u']')) {
            group = line.mid(1, line.size() - 2);
            if (!groupOk.match(group).hasMatch())
                group.clear();
        } else if (const qsizetype eq = line.indexOf(u'='); eq > 0 && !group.isEmpty()) {
            const QString key = line.left(eq).trimmed(), value = line.mid(eq + 1).trimmed();
            if (keyOk.match(key).hasMatch() && valueOk.match(value).hasMatch())
                out[group].insert(key, value);
        }
    }
    return out;
}

QByteArray writeColorsFile(const Skins::Scheme &s, const QString &name)
{
    QString plain = name;
    plain.remove(QRegularExpression(u"[^\\p{L}\\p{N} ._()-]"_s));
    QString out = u"[General]\nName=%1\nColorScheme=%1\n"_s.arg(plain);
    for (auto g = s.cbegin(); g != s.cend(); ++g) {
        out += u"\n["_s + g.key() + u"]\n"_s;
        for (auto k = g->cbegin(); k != g->cend(); ++k)
            out += k.key() + u'=' + k.value() + u'\n';
    }
    return out.toUtf8();
}

// a whole scheme from the few colours a skin names: window, view, text and
// accent are needed, the rest is worked out from them
Skins::Scheme fromFew(const QJsonObject &o)
{
    const auto get = [&o](const QString &key, const QColor &otherwise = {}) {
        const QColor c = QColor::fromString(o.value(key).toString());
        return c.isValid() ? c : otherwise;
    };
    const QColor window = get(u"window"_s), view = get(u"view"_s), text = get(u"text"_s), accent = get(u"accent"_s);
    if (!window.isValid() || !view.isValid() || !text.isValid() || !accent.isValid())
        return {};
    const bool dark = isDark(window);
    const QColor button = get(u"button"_s, blend(window, text, dark ? 0.08 : 0.03));
    const QColor header = get(u"header"_s, blend(window, text, 0.04));
    const QColor accentText = get(u"accentText"_s, isDark(accent) ? QColor(Qt::white) : QColor(0x10, 0x14, 0x18));
    const QColor link = get(u"link"_s, accent);
    const QColor negative = get(u"negative"_s, dark ? QColor(0xed, 0x5f, 0x6a) : QColor(0xc4, 0x2b, 0x3c));
    const QColor neutral = get(u"neutral"_s, dark ? QColor(0xf2, 0xa1, 0x4a) : QColor(0xb3, 0x62, 0x00));
    const QColor positive = get(u"positive"_s, dark ? QColor(0x4f, 0xc9, 0x7f) : QColor(0x1b, 0x86, 0x4a));

    Skins::Scheme s;
    const auto set = [&](const QString &name, const QColor &bg, const QColor &alt, const QColor &fg) {
        s[u"Colors:"_s + name] = {
            {u"BackgroundNormal"_s, toText(bg)},
            {u"BackgroundAlternate"_s, toText(alt)},
            {u"ForegroundNormal"_s, toText(fg)},
            {u"ForegroundInactive"_s, toText(get(u"dim"_s, blend(fg, bg, 0.38)))},
            {u"ForegroundActive"_s, toText(accent)},
            {u"ForegroundLink"_s, toText(link)},
            {u"ForegroundVisited"_s, toText(blend(link, dark ? QColor(0xc0, 0x80, 0xd0) : QColor(0x80, 0x40, 0x90), 0.6))},
            {u"ForegroundNegative"_s, toText(negative)},
            {u"ForegroundNeutral"_s, toText(neutral)},
            {u"ForegroundPositive"_s, toText(positive)},
            {u"DecorationFocus"_s, toText(accent)},
            {u"DecorationHover"_s, toText(accent)},
        };
    };
    set(u"Window"_s, window, blend(window, text, 0.05), text);
    set(u"View"_s, view, blend(view, text, 0.06), text);
    set(u"Button"_s, button, blend(button, accent, 0.25), text);
    set(u"Tooltip"_s, blend(window, text, 0.05), window, text);
    set(u"Complementary"_s, window, blend(window, text, 0.05), text);
    set(u"Header"_s, header, window, text);
    set(u"Header][Inactive"_s, window, header, text);
    set(u"Selection"_s, accent, blend(accent, view, 0.25), accentText);
    auto &sel = s[u"Colors:Selection"_s];
    sel[u"ForegroundInactive"_s] = toText(blend(accentText, accent, 0.25));
    sel[u"ForegroundActive"_s] = sel[u"ForegroundLink"_s] = sel[u"ForegroundVisited"_s] = toText(accentText);
    s[u"WM"_s] = {
        {u"activeBackground"_s, toText(header)},
        {u"activeForeground"_s, toText(text)},
        {u"activeBlend"_s, toText(text)},
        {u"inactiveBackground"_s, toText(window)},
        {u"inactiveForeground"_s, toText(blend(text, window, 0.4))},
        {u"inactiveBlend"_s, toText(blend(text, window, 0.4))},
    };
    return s;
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
    m_systemIcons = QIcon::themeName();
    m_systemStyle = QApplication::style()->name();
    m_systemPalette = QGuiApplication::palette();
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
    if (skin.isValid()) {
        const QString sound = skin.json.value(u"sound"_s).toString();
        if (sound.contains(u'.'))
            Sounds::instance()->setSkinSound(skin.dir + u'/' + sound);
    }
    // the system's light or dark mode changed
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (m_active.isEmpty())
            pickIcons(false, false);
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
    const QPalette system = m_active.isEmpty() ? QGuiApplication::palette() : m_systemPalette;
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

void Skins::pickIcons(bool skinned, bool dark)
{
    // Outside Plasma the system's icon theme lacks most of the names the
    // window asks for: Breeze, light or dark after the colours. On Plasma
    // the user's own theme, unless the skin is dark where the desktop is
    // light or the other way round.
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    const bool plasma = qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(u"KDE"_s, Qt::CaseInsensitive);
    const bool systemDark = scheme == Qt::ColorScheme::Dark
        || (scheme == Qt::ColorScheme::Unknown && isDark(QGuiApplication::palette().window().color()));
    if (plasma && (!skinned || dark == systemDark))
        QIcon::setThemeName(m_systemIcons);
    else
        QIcon::setThemeName((skinned ? dark : systemDark) ? u"breeze-dark"_s : u"breeze"_s);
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
        if (QApplication::style()->name() != m_systemStyle)
            QApplication::setStyle(m_systemStyle);
#endif
        QApplication::setPalette(QPalette());
        pickIcons(false, false);
        return;
    }
    const bool dark = isDark(color(skin.scheme, u"Window"_s, u"BackgroundNormal"_s));
#ifndef Q_OS_WIN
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
    QApplication::setPalette(paletteOf(skin.scheme));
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
        return no(tr("The skin couldn't be saved in %1.").arg(QDir::toNativeSeparators(folder())));
    }
    if (worn)
        setActive(id);
    else
        Q_EMIT changed();
    return id;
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
