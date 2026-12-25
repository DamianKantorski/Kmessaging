// The app's own emoji (assets/emoji-font, Microsoft's Fluent UI Emoji) in place
// of the system's, whose look and age differ: Windows 10's know none newer than
// 2019. What the own set lacks (countries' flags, couples, families) the
// system's font draws.
#pragma once

#include <QString>

namespace emojifont {

// built in: needs Qt 6.9, which can set the emoji font of the whole app
bool available();
// the own set for all the app's text, or the system's again; false when the
// font can't be loaded
bool use(bool own);

// the font family to draw this one emoji with
QString familyFor(const QString &emoji);
// whether that font has it (no empty box, no family in pieces)
bool drawn(const QString &emoji);

// A couple or a family is several people joined, each of whom the own set has:
// Qt would draw them side by side. Such a piece of HTML text gets the system's
// emoji font; the text comes back as it was when there is none.
QString withSystemFamilies(const QString &html, const QString &systemFamily);
// the same, when the own set is on
QString html(const QString &html);
bool isFamily(const QString &emoji);

} // namespace emojifont
