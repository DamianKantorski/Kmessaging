// A skin's colours: from the few it names to the whole scheme KDE's .colors
// files hold, and back for the editor. Colours only, nothing of the app.
#pragma once

#include <QByteArray>
#include <QColor>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>

namespace skinscheme {

// as KDE's .colors files have it: group -> key -> value
using Scheme = QMap<QString, QMap<QString, QString>>;

QColor parseColor(const QString &v);
QString toText(const QColor &c);
QColor blend(const QColor &a, const QColor &b, double t);
bool isDark(const QColor &c);
QColor color(const Scheme &s, const QString &set, const QString &key, const QColor &otherwise = {});

Scheme parseColorsFile(const QByteArray &data);
QByteArray writeColorsFile(const Scheme &s, const QString &name);

// the names of a skin's colours (docs/skins.md): the first four are needed
QStringList names();
// a whole scheme from them; empty when a needed one is missing
Scheme fromFew(const QJsonObject &o);
// all of them as a scheme has them, also those a skin left to be worked out
QJsonObject few(const Scheme &s);
// what bubbles have when the skin names no colour for them
QColor ownBubble(const Scheme &s);
QColor otherBubble(const Scheme &s);

// WCAG's contrast, 1 to 21; text wants 4.5
double contrast(const QColor &a, const QColor &b);

} // namespace skinscheme
