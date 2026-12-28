// Windows: when the app dies (a fault, an uncaught exception, abort()), the
// reason and the call stack (module + offset per frame) go to the log file,
// since a GUI program has nowhere else to say it.
#pragma once

class QString;

void installCrashLog(const QString &logPath);
// the same to this file too (crashwatch.h)
void alsoCrashLog(const QString &path);
