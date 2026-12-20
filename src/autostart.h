#pragma once

#include <QString>

// Starting with the desktop session, in the tray (--hidden).
// Outside Flatpak: an XDG autostart entry in ~/.config/autostart, read back
// as the truth. Inside Flatpak the sandbox can't write there: the XDG
// Background portal is asked instead, and what was asked is remembered.
namespace Autostart {
bool inFlatpak();
// the entry is there (outside Flatpak); inside, nothing to read back
bool enabled();
// false when the entry couldn't be written (or the portal call sent)
bool setEnabled(bool on);
QString entryPath();
#ifdef Q_OS_WIN
// the entry made to point at this program again, if it is on
void refresh();
#endif
}
