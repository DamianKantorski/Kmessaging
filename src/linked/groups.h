// The linked groups: a name and the chats, of any networks, that make one.
// A small JSON file beside the accounts (accountdirs), each flavour its own.
#pragma once

#include <QList>
#include <QString>

namespace linked
{
struct Member {
    QString chat;    // "wa:…", "tg:…"
    QString name;    // as last seen: for when its network is logged out
    bool operator==(const Member &) const = default;
};

struct Group {
    QString id;      // "ln:<random>"
    QString name;
    QList<Member> members;
    QString target;  // the member's chat an answer goes to
    bool pinned = false;
    bool operator==(const Group &) const = default;
};

// an unreadable file is kept beside as .broken, never written over
QList<Group> load(const QString &file);
bool save(const QString &file, const QList<Group> &groups);

inline constexpr QLatin1StringView kPrefix{"ln:"};
QString newId();
}
