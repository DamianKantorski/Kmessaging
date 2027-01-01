// Where Telegram's and Session's accounts live: each flavour of the app
// (stable, dev) has its own, as the bridge daemons do. A newer library in the
// development version never touches the stable one's databases then. The
// settings, skins, sounds and emotes stay common.
//
//   stable  ~/.local/share/kmessaging/{telegram,session}
//   dev     ~/.local/share/kmessaging-dev/{telegram,session}
//
// (Until 0.7.0 both used the stable one's.) When one flavour goes over to the
// other (Updater), the accounts are moved.
#pragma once

#include <QString>

namespace accountdirs {

constexpr bool kDev =
#ifdef KMESSAGING_IS_DEV
    true;
#else
    false;
#endif

QString data(bool dev = kDev);
// the bridge's: ~/.local/share/<name>; on Android the app's own folder (the
// common one there is open to other apps)
QString bridged(const QString &name);
QString telegram(bool dev = kDev);
QString session(bool dev = kDev);
// Session's folders in the app's cache: "session-files" (named by message
// numbers, which two databases have in common), "session-cache", "session-network"
QString sessionCache(const QString &name, bool dev = kDev);
// QSettings("kmessaging", ...): the open tabs and drafts, which go when an
// account is logged out
QString workspace(bool dev = kDev);

// whether a folder has an account, as the app that used it last noted;
// Unknown: a database from before 0.7.0
enum class Account { None, Unknown, There };
Account account(const QString &dir, const QString &database);
void note(const QString &dir, bool there);

// the folder `from` in the place of `to`, whose own is kept beside it as
// <to>.before-<stamp>. Only when there is an account to move: an empty
// database never takes a real one's place. True when it was moved
bool move(const QString &from, const QString &to, const QString &database, const QString &stamp);
// all of the other flavour's accounts to this one: Telegram, Session, the
// tabs with them
void moveAll(bool fromDev, const QString &stamp);
bool any(bool dev);

} // namespace accountdirs
