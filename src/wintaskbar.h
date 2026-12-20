#pragma once

class QWindow;

// Windows: the unread count as an overlay on the window's taskbar button
// (ITaskbarList3), what the Unity launcher badge is on Linux.
namespace WinTaskbar {
// n <= 0 takes the badge away; without a window on screen nothing happens
// (Desktop sets it again when the window comes back)
void setBadge(QWindow *window, int n);
}
