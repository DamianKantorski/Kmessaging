// The databases of the libraries that speak a network's protocol (TDLib,
// libsession) go one way: a newer library changes them as it opens them, and
// an older one can't read them afterwards (TDLib ends the whole app). So:
//
//  - beside each database is kept the day of the newest library that had it;
//    an older one does not open it;
//  - before a newer library opens it, it is copied to before-update/<day>;
//  - a change that did not end (a crash, an error) is undone from the copy;
//  - an older app may go back to the newest copy it can read. What it
//    replaces is kept as a copy too, for the newer app.
//
// Files only, no Qt GUI, nothing of the libraries: tests/tst_dbcopies.cpp.
#pragma once

#include <QString>
#include <QStringList>

namespace dbcopies {

struct Database {
    QString dir;          // the account's folder
    QStringList files;    // the database: files or folders in it ("db")
    QString main;         // there when there is a database ("db/td.binlog")
    QString dayFile;      // "tdlib-day"
    int ours = 0;         // our library's day, as 20261221
    int unmarked = 0;     // the day of a database without a dayFile
};

enum class State {
    None,       // no database yet
    Same,
    Older,      // ours will change it
    Newer,      // not ours to open
    CutShort,   // ours began to change it and did not say it ended
};
State state(const Database &db);
int day(const Database &db);

// All these give an error for the user, or an empty string.

// a copy of the database as it is, under its day. Slow for a big one: may
// run off the GUI thread
QString save(const Database &db);
// right before our library opens it: from now on it is ours. changing: it
// was older, and ended() is to come
QString begin(const Database &db, bool changing);
void ended(const Database &db);
// after CutShort, or an error on opening: the database as it was before
QString undo(const Database &db);
// this library's change was undone before: not tried again unasked, or a
// library that crashes on the database would do so at every start
bool failedBefore(const Database &db);
// the newest copy our library can read, 0 without one; and the change to it
int usableCopy(const Database &db);
QString goBack(const Database &db);

// copies go after 30 days, and all but the two newest
void prune(const Database &db);
void removeCopies(const Database &db);
qint64 copiesSize(const Database &db);

} // namespace dbcopies
