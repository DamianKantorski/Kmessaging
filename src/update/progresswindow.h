#pragma once

#include <string>

namespace kmupdate {

// The small window over an update (Windows): the app's icon, what is going on
// and a bar that moves. The service, which has no desktop, starts itself with
// --progress as the user for it, and ends it when the update is in.
int showProgress(const std::wstring &version, bool appComesBack);

} // namespace kmupdate
