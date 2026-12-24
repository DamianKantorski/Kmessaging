#include "skinscheme.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace skinscheme {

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

QColor color(const Scheme &s, const QString &set, const QString &key, const QColor &otherwise)
{
    const QColor c = parseColor(s.value(u"Colors:"_s + set).value(key));
    return c.isValid() ? c : otherwise;
}

// only what makes up a colour scheme, only with colours and numbers in it:
// the file goes to KConfig, where other values could mean more
Scheme parseColorsFile(const QByteArray &data)
{
    static const QRegularExpression groupOk(
        u"^(Colors:(View|Window|Button|Selection|Tooltip|Complementary|Header)|Colors:Header\\]\\[Inactive|ColorEffects:(Disabled|Inactive)|WM)$"_s);
    static const QRegularExpression keyOk(u"^[A-Za-z]{1,40}$"_s);
    static const QRegularExpression valueOk(u"^([0-9]{1,3}( ?, ?[0-9]{1,3}){2,3}|#[0-9A-Fa-f]{6}|-?[0-9]{1,4}(\\.[0-9]{1,6})?|true|false)$"_s);
    Scheme out;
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

QByteArray writeColorsFile(const Scheme &s, const QString &name)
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
Scheme fromFew(const QJsonObject &o)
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

    Scheme s;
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

QStringList names()
{
    return {u"window"_s, u"view"_s, u"text"_s, u"accent"_s, u"button"_s, u"header"_s, u"dim"_s, u"accentText"_s,
            u"link"_s, u"positive"_s, u"neutral"_s, u"negative"_s};
}

QJsonObject few(const Scheme &s)
{
    const QColor window = color(s, u"Window"_s, u"BackgroundNormal"_s), text = color(s, u"Window"_s, u"ForegroundNormal"_s);
    const QColor view = color(s, u"View"_s, u"BackgroundNormal"_s, window);
    const QColor accent = color(s, u"Selection"_s, u"BackgroundNormal"_s,
                                color(s, u"View"_s, u"DecorationFocus"_s, QColor(61, 174, 233)));
    if (!window.isValid() || !text.isValid())
        return {};
    const auto of = [&s](const char *set, const char *key, const QColor &otherwise) {
        return color(s, QLatin1StringView(set), QLatin1StringView(key), otherwise).name();
    };
    return {{u"window"_s, window.name()},
            {u"view"_s, view.name()},
            {u"text"_s, text.name()},
            {u"accent"_s, accent.name()},
            {u"button"_s, of("Button", "BackgroundNormal", window)},
            {u"header"_s, of("Header", "BackgroundNormal", window)},
            {u"dim"_s, of("Window", "ForegroundInactive", blend(text, window, 0.38))},
            {u"accentText"_s, of("Selection", "ForegroundNormal", isDark(accent) ? Qt::white : Qt::black)},
            {u"link"_s, of("View", "ForegroundLink", accent)},
            {u"positive"_s, of("Window", "ForegroundPositive", QColor(0x27, 0xae, 0x60))},
            {u"neutral"_s, of("Window", "ForegroundNeutral", QColor(0xf6, 0x74, 0x00))},
            {u"negative"_s, of("Window", "ForegroundNegative", QColor(0xda, 0x44, 0x53))}};
}

QColor ownBubble(const Scheme &s)
{
    const QJsonObject f = few(s);
    return blend(QColor(f.value(u"window"_s).toString()), QColor(f.value(u"accent"_s).toString()), 0.28);
}

QColor otherBubble(const Scheme &s)
{
    return color(s, u"Window"_s, u"BackgroundAlternate"_s,
                 blend(color(s, u"Window"_s, u"BackgroundNormal"_s), color(s, u"Window"_s, u"ForegroundNormal"_s), 0.05));
}

double contrast(const QColor &a, const QColor &b)
{
    const auto luminance = [](const QColor &c) {
        const auto ch = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
        return 0.2126 * ch(c.redF()) + 0.7152 * ch(c.greenF()) + 0.0722 * ch(c.blueF());
    };
    const double la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

} // namespace skinscheme
