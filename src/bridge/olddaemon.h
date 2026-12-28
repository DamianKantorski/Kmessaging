// Until 0.9 the bridge was a program of its own (<exe>-bridged), a user
// service or started by the app, and went on after the app was closed. One
// that still runs after an update has the bridge's data open, and two bridges
// on one database would break the encryption sessions: it is stopped before
// the bridge in the app starts.
#pragma once

#include <QString>

namespace olddaemon
{
// waits until it is gone; at once when there is none
void stop(const QString &name);
}
