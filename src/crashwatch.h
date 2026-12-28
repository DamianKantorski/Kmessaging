// When the app dies: what died and where goes to a file (<state
// folder>/kmessaging/<exe>.crash), written by the app's handlers here (C++)
// or by Go itself (the bridge, kmb_start's crash_file), and then a window says
// so and offers to report it (qml/CrashWindow.qml).
//
// The dying process can't show it. A second one of the same program waits for
// its end from the start, asleep: a fork that shares its memory (Linux) or
// the program started again, which does nothing else (Windows). If the file
// has something in it then, that one becomes the window (--crashed). A quit,
// a kill or a logout leaves the file empty and nothing is shown.
#pragma once

#include <QString>

namespace crashwatch
{
// first thing in main(), before any thread. false: this process was only the
// waiting one, leave
bool start(int argc, char **argv);
// this is the one instance: its end is watched from now on
void watch();
// Go is in the process, its code at `inside`: its handlers have taken the
// place of ours, for good reason (a nil in Go is an error, not the end) but
// a fault of the app's would be told with Go's stack. Each its own from now on
void withGo(const void *inside);
// the app is closing by itself: what happens from here on is no crash to show
void finished();

// this process is the window
bool isWindow();
// the file, for Go
QString file();
// the last crash not shown yet (the window could not open): once
bool takeUnseen();
// shown: kept as seen(), for the report
void setSeen();
QString seenFile();
}
