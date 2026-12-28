// How much memory the app takes and of what, in its log (applog.h): a line a
// minute after the start and then every ten minutes. Numbers only, never what
// they count: the log goes with problem reports.
#pragma once

class QQmlApplicationEngine;

namespace memorylog
{
void start(QQmlApplicationEngine *engine);
}
