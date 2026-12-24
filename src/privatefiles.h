// The app's folders (accounts' databases, settings and drafts, cached pictures
// from chats) opened to their owner only, whatever the umask: TDLib and
// QSettings make their files readable by everyone. The folder's own mode is
// enough, as nothing in it can be reached without passing it.
#pragma once

#include <QStringList>

namespace privatefiles {

// the app's data, cache and settings folders
QStringList folders();

// makes each folder if it isn't there and takes everyone else's access to it;
// false if one of them could not be (logged). Windows: nothing to do, the
// user's profile is private there already
bool protect(const QStringList &folders);

} // namespace privatefiles
