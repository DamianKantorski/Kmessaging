#include "messagegroups.h"

#include <QDateTime>
#include <QHash>

#include <algorithm>
#include <numeric>

using namespace Qt::StringLiterals;

namespace {

// so many one under another take a screen or more: one bubble instead
constexpr int kRun = 5;
// WhatsApp's apps fold four already, when sent one right after another
constexpr int kWhatsAppRun = 4;
constexpr qint64 kWhatsAppGapMs = 60'000;
// how long a network may take to delete a message, once its bubble is gone;
// and the longest a bubble falls apart, at the slowest (Settings.dustSpeed)
constexpr int kAnswerMs = 15'000;
constexpr int kHeldMs = 45'000;

bool isMedia(const QVariantMap &m)
{
    const QString kind = m.value(u"body_case"_s).toString();
    return (kind == "image"_L1 || kind == "video"_L1) && !m.value(u"revoked"_s).toBool();
}

QString senderOf(const QVariantMap &m)
{
    return m.value(u"from_me"_s).toBool() ? u"me"_s : m.value(u"sender"_s).toMap().value(u"id"_s).toString();
}

qint64 timeOf(const QVariantMap &m)
{
    return m.value(u"t_ms"_s).toLongLong();
}

bool together(const QVariantMap &a, const QVariantMap &b, bool *explicitKey)
{
    // (in linked chats one's own messages come from several networks)
    if (!isMedia(a) || !isMedia(b) || senderOf(a) != senderOf(b) || a.value(u"chat_id"_s) != b.value(u"chat_id"_s))
        return false;
    const QString ka = a.value(u"album_key"_s).toString();
    const QString kb = b.value(u"album_key"_s).toString();
    if (!ka.isEmpty() || !kb.isEmpty()) {
        *explicitKey = true;
        return ka == kb;
    }
    *explicitKey = false;
    // a caption or a reply makes a photo a message of its own
    for (const QVariantMap *m : {&a, &b})
        if (!m->value(u"text"_s).toString().isEmpty() || !m->value(u"reply_to"_s).toMap().isEmpty())
            return false;
    // the day's heading stands between them
    return QDateTime::fromMSecsSinceEpoch(timeOf(a)).date() == QDateTime::fromMSecsSinceEpoch(timeOf(b)).date();
}

// one album row out of its members' rows (oldest first)
QVariantMap albumItem(const QList<QVariantMap> &members)
{
    // the newest one's time, status and id: where the bubble sits
    QVariantMap item = members.last();
    item[u"body_case"_s] = u"album"_s;
    item[u"album"_s] = QVariantMap{{u"expected"_s, int(members.size())},
                                   {u"items"_s, [&] {
                                        QVariantList l;
                                        for (const QVariantMap &m : members)
                                            l << m;
                                        return l;
                                    }()}};
    // the caption is the one a member carries (Telegram: the first)
    item.remove(u"text"_s);
    item.remove(u"text_html"_s);
    for (const QVariantMap &m : members) {
        if (!m.value(u"text"_s).toString().isEmpty()) {
            item[u"text"_s] = m.value(u"text"_s);
            if (m.contains(u"text_html"_s))
                item[u"text_html"_s] = m.value(u"text_html"_s);
            break;
        }
    }
    item[u"reply_to"_s] = members.first().value(u"reply_to"_s);
    // everyone's reactions to any of them, as one row of chips
    QVariantList counts, reactions;
    QHash<QString, int> at;
    QStringList ids;
    for (const QVariantMap &m : members) {
        ids << m.value(u"id"_s).toString();
        for (const QVariant &v : m.value(u"reaction_counts"_s).toList()) {
            const QVariantMap rc = v.toMap();
            const QString e = rc.value(u"emoji"_s).toString();
            if (auto it = at.find(e); it != at.end()) {
                QVariantMap merged = counts[*it].toMap();
                merged[u"count"_s] = merged.value(u"count"_s).toInt() + rc.value(u"count"_s).toInt();
                merged[u"mine"_s] = merged.value(u"mine"_s).toBool() || rc.value(u"mine"_s).toBool();
                counts[*it] = merged;
            } else {
                at.insert(e, int(counts.size()));
                counts << rc;
            }
        }
        reactions << m.value(u"reactions"_s).toList();
    }
    item[u"reaction_counts"_s] = counts;
    item[u"reactions"_s] = reactions;
    item[u"album_ids"_s] = ids;
    return item;
}

} // namespace

MessageGroups::MessageGroups(QObject *parent)
    : QAbstractListModel(parent)
{
    m_heldTimeout.setSingleShot(true);
    connect(&m_heldTimeout, &QTimer::timeout, this, [this] {
        const QStringList ids = m_held.keys();
        m_held.clear();
        refresh();
        for (const QString &id : ids)
            emit unheld(id);
    });
}

int MessageGroups::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant MessageGroups::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size())
        return {};
    const Entry &e = m_entries.at(index.row());
    switch (role) {
    case IdRole: return e.id;
    case ItemRole: return e.item;
    case IndexRole: return index.row();
    }
    return {};
}

QHash<int, QByteArray> MessageGroups::roleNames() const
{
    // the View's names: a delegate cannot tell the two apart
    return {{IdRole, "rowId"}, {ItemRole, "item"}, {IndexRole, "rowIndex"}};
}

void MessageGroups::setSource(QAbstractItemModel *s)
{
    if (m_source == s)
        return;
    for (const auto &c : std::as_const(m_connections))
        disconnect(c);
    m_connections.clear();
    m_source = s;
    if (s) {
        // in step at once, not later: the chat pane reads the list right
        // after the source says it changed (staying at the newest message)
        auto again = [this] { refresh(); };
        m_connections << connect(s, &QAbstractItemModel::rowsInserted, this, again)
                      << connect(s, &QAbstractItemModel::rowsRemoved, this, again)
                      << connect(s, &QAbstractItemModel::rowsMoved, this, again)
                      << connect(s, &QAbstractItemModel::dataChanged, this, again)
                      << connect(s, &QAbstractItemModel::layoutChanged, this, again)
                      << connect(s, &QAbstractItemModel::modelReset, this, &MessageGroups::reset);
    }
    reset();
    emit sourceChanged();
}

void MessageGroups::setService(const QString &s)
{
    if (m_service == s)
        return;
    m_service = s;
    emit serviceChanged();
    refresh();
}

void MessageGroups::setHideDeleted(bool on)
{
    if (m_hideDeleted == on)
        return;
    m_hideDeleted = on;
    emit hideDeletedChanged();
    refresh();
}

QList<QList<int>> MessageGroups::groups(const QList<QVariantMap> &rows, bool whatsApp)
{
    QList<QList<int>> out;
    int i = 0;
    while (i < rows.size()) {
        QList<int> run{i};
        bool keyed = false;
        int j = i + 1;
        while (j < rows.size()) {
            bool k = false;
            if (!together(rows[j - 1], rows[j], &k))
                break;
            keyed = k;
            run << j++;
        }
        // a run without an album key folds only when it is long enough
        bool fold = keyed || run.size() >= kRun;
        const bool fromWhatsApp = whatsApp || rows[i].value(u"id"_s).toString().startsWith("wa:"_L1);
        if (!fold && fromWhatsApp && run.size() >= kWhatsAppRun) {
            fold = true;
            for (qsizetype k = 1; k < run.size(); ++k)
                fold = fold && qAbs(timeOf(rows[run[k]]) - timeOf(rows[run[k - 1]])) <= kWhatsAppGapMs;
        }
        if (run.size() == 1 || !fold) {
            for (int r : run)
                out << QList<int>{r};
        } else {
            out << run;
        }
        i = j;
    }
    return out;
}

QList<MessageGroups::Entry> MessageGroups::build() const
{
    QList<Entry> out;
    if (!m_source)
        return out;
    const QHash<int, QByteArray> names = m_source->roleNames();
    const int idRole = names.key("rowId", -1);
    const int itemRole = names.key("item", -1);
    QList<QVariantMap> rows;
    QStringList ids;
    const int n = m_source->rowCount();
    rows.reserve(n);
    for (int r = 0; r < n; ++r) {
        const QModelIndex ix = m_source->index(r, 0);
        const QVariantMap row = m_source->data(ix, itemRole).toMap();
        if (m_hideDeleted && row.value(u"revoked"_s).toBool())
            continue;
        rows << row;
        ids << m_source->data(ix, idRole).toString();
    }
    for (const QList<int> &g : groups(rows, m_service == "whatsapp"_L1)) {
        if (g.size() == 1) {
            out << Entry{ids[g.first()], rows[g.first()], {ids[g.first()]}};
            continue;
        }
        QList<QVariantMap> members;
        QStringList memberIds;
        for (int r : g) {
            members << rows[r];
            memberIds << ids[r];
        }
        // oldest first, and in the sender's order where the time is the
        // same (the parts of one message)
        QList<int> order(members.size());
        std::iota(order.begin(), order.end(), 0);
        // (the rows come newest first: so do those of one moment)
        std::reverse(order.begin(), order.end());
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            const qint64 ta = members[a].value(u"t_ms"_s).toLongLong(), tb = members[b].value(u"t_ms"_s).toLongLong();
            if (ta != tb)
                return ta < tb;
            return members[a].value(u"album_order"_s).toLongLong() < members[b].value(u"album_order"_s).toLongLong();
        });
        QList<QVariantMap> sorted;
        QStringList sortedIds;
        for (int k : order) {
            sorted << members[k];
            sortedIds << memberIds[k];
        }
        members = sorted;
        memberIds = sortedIds;
        out << Entry{memberIds.last(), albumItem(members), memberIds};
    }
    return out;
}

void MessageGroups::hold(const QString &id)
{
    for (const Entry &e : std::as_const(m_entries))
        if (e.id == id) {
            m_held.insert(id, Held{e});
            m_heldTimeout.start(kHeldMs);
            return;
        }
}

QString MessageGroups::fate(const QString &id) const
{
    const auto it = m_held.constFind(id);
    if (it == m_held.cend() || !m_source)
        return u"same"_s;
    const QHash<int, QByteArray> names = m_source->roleNames();
    const int idRole = names.key("rowId", -1);
    const int itemRole = names.key("item", -1);
    int left = 0, marks = 0;
    for (int r = 0; r < m_source->rowCount(); ++r) {
        const QModelIndex ix = m_source->index(r, 0);
        if (!it->entry.members.contains(m_source->data(ix, idRole).toString()))
            continue;
        const bool mark = m_source->data(ix, itemRole).toMap().value(u"revoked"_s).toBool();
        if (mark && m_hideDeleted)
            continue;
        ++left;
        marks += mark;
    }
    return left == 0 ? u"gone"_s : marks == left ? u"revoked"_s : u"same"_s;
}

void MessageGroups::release(const QString &id, bool now)
{
    const auto it = m_held.find(id);
    if (it == m_held.end())
        return;
    if (now)
        m_held.erase(it);
    else
        it->letGo = true;
    refresh();
    if (!m_held.isEmpty() && std::all_of(m_held.cbegin(), m_held.cend(), [](const Held &h) { return h.letGo; }))
        m_heldTimeout.start(kAnswerMs);
    if (now)
        emit unheld(id);
}

// the held entries back where they were, in place of what their messages
// make now
void MessageGroups::keepHeld(QList<Entry> &next)
{
    for (const QString &id : m_held.keys())
        if (m_held[id].letGo && fate(id) != "same"_L1)
            m_held.remove(id);
    // in the list's order: one's place may be told by another held one
    for (qsizetype k = 0; k < m_entries.size(); ++k) {
        const auto it = m_held.constFind(m_entries[k].id);
        if (it == m_held.cend())
            continue;
        const QStringList &mine = it->entry.members;
        next.removeIf([&mine](const Entry &e) {
            return std::any_of(e.members.cbegin(), e.members.cend(), [&mine](const QString &m) { return mine.contains(m); });
        });
        // after the nearest entry above it that is still there
        qsizetype at = 0;
        for (qsizetype up = k - 1; up >= 0 && at == 0; --up)
            for (qsizetype n = 0; n < next.size(); ++n)
                if (next[n].id == m_entries[up].id) {
                    at = n + 1;
                    break;
                }
        // (nothing above it: new messages may have come before it)
        if (at == 0 && k + 1 < m_entries.size())
            for (qsizetype n = 0; n < next.size(); ++n)
                if (next[n].id == m_entries[k + 1].id)
                    at = n;
        next.insert(at, it->entry);
    }
}

void MessageGroups::findUnsent()
{
    using Found = QList<std::pair<qint64, QString>>;
    Found failed, pending;
    const auto look = [&](const QVariantMap &m) {
        if (!m.value(u"from_me"_s).toBool() || m.value(u"revoked"_s).toBool())
            return;
        const QString status = m.value(u"status"_s).toString();
        Found *to = status == "MESSAGE_STATUS_FAILED"_L1 ? &failed : status == "MESSAGE_STATUS_PENDING"_L1 ? &pending : nullptr;
        if (to)
            *to << std::pair(m.value(u"t_ms"_s).toLongLong(), m.value(u"id"_s).toString());
    };
    for (const Entry &e : std::as_const(m_entries)) {
        if (e.members.size() > 1)
            for (const QVariant &v : e.item.value(u"album"_s).toMap().value(u"items"_s).toList())
                look(v.toMap());
        else
            look(e.item);
    }
    const auto ids = [](Found &found) {
        std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        QStringList out;
        for (const auto &f : std::as_const(found))
            out << f.second;
        return out;
    };
    if (const QStringList now = ids(failed); now != m_failed) {
        m_failed = now;
        emit failedIdsChanged();
    }
    if (const QStringList now = ids(pending); now != m_pending) {
        m_pending = now;
        emit pendingIdsChanged();
    }
}

void MessageGroups::reset()
{
    m_held.clear();
    beginResetModel();
    m_entries = build();
    endResetModel();
    findUnsent();
    emit countChanged();
}

void MessageGroups::refresh()
{
    QList<Entry> next = build();
    const QStringList held = m_held.keys();
    if (!held.isEmpty())
        keepHeld(next);
    const qsizetype before = m_entries.size();

    // the same entries at both ends stay (changed ones are reported changed);
    // what lies between is replaced
    qsizetype head = 0;
    while (head < m_entries.size() && head < next.size() && m_entries[head].id == next[head].id)
        ++head;
    qsizetype tail = 0;
    while (tail < m_entries.size() - head && tail < next.size() - head
           && m_entries[m_entries.size() - 1 - tail].id == next[next.size() - 1 - tail].id)
        ++tail;

    const qsizetype oldMid = m_entries.size() - head - tail;
    const qsizetype newMid = next.size() - head - tail;
    if (oldMid > 0) {
        beginRemoveRows({}, int(head), int(head + oldMid - 1));
        m_entries.remove(head, oldMid);
        endRemoveRows();
    }
    if (newMid > 0) {
        beginInsertRows({}, int(head), int(head + newMid - 1));
        for (qsizetype k = 0; k < newMid; ++k)
            m_entries.insert(head + k, next[head + k]);
        endInsertRows();
    }
    for (qsizetype k = 0; k < m_entries.size(); ++k) {
        if (m_entries[k].item != next[k].item || m_entries[k].members != next[k].members) {
            m_entries[k] = next[k];
            emit dataChanged(index(int(k)), index(int(k)));
        }
    }
    findUnsent();
    if (m_entries.size() != before)
        emit countChanged();
    for (const QString &id : held)
        if (!m_held.contains(id))
            emit unheld(id);
}

namespace
{
bool sameDay(qint64 a, qint64 b)
{
    return std::abs(a - b) < 24 * 3600 * 1000 && QDateTime::fromMSecsSinceEpoch(a).date() == QDateTime::fromMSecsSinceEpoch(b).date();
}

// b follows a in one run
bool joins(const QVariantMap &a, const QVariantMap &b)
{
    const qint64 ta = a.value(u"t_ms"_s).toLongLong(), tb = b.value(u"t_ms"_s).toLongLong();
    if (!ta || !tb || tb - ta >= 5 * 60 * 1000 || a.value(u"body_case"_s) == u"system"_s || b.value(u"body_case"_s) == u"system"_s)
        return false;
    const QVariantMap sa = a.value(u"sender"_s).toMap(), sb = b.value(u"sender"_s).toMap();
    return !sa.isEmpty() && !sb.isEmpty() && sa.value(u"id"_s) == sb.value(u"id"_s) && a.value(u"chat_id"_s) == b.value(u"chat_id"_s)
        && sameDay(ta, tb);
}
}

int MessageGroups::seams(int row) const
{
    if (row < 0 || row >= m_entries.size())
        return 0;
    const QVariantMap &m = m_entries.at(row).item;
    // (newest first)
    const QVariantMap older = get(row + 1), newer = get(row - 1);
    const qint64 before = older.value(u"t_ms"_s).toLongLong();
    int out = 0;
    if (!before || !sameDay(before, m.value(u"t_ms"_s).toLongLong()))
        out |= NewDay;
    if (joins(older, m))
        out |= Continued;
    if (joins(m, newer))
        out |= GoesOn;
    return out;
}

QVariantMap MessageGroups::get(int row) const
{
    if (row < 0 || row >= m_entries.size())
        return {};
    return m_entries.at(row).item;
}

int MessageGroups::indexOf(const QString &id) const
{
    for (qsizetype k = 0; k < m_entries.size(); ++k)
        if (m_entries[k].members.contains(id))
            return int(k);
    return -1;
}

QVariantMap MessageGroups::byId(const QString &id) const
{
    for (const Entry &e : m_entries) {
        if (e.id == id && e.members.size() == 1)
            return e.item;
        if (!e.members.contains(id) && e.item.value(u"body_case"_s).toString() != "album"_L1)
            continue;
        for (const QVariant &v : e.item.value(u"album"_s).toMap().value(u"items"_s).toList())
            if (v.toMap().value(u"id"_s).toString() == id)
                return v.toMap();
    }
    return {};
}

QVariantList MessageGroups::media() const
{
    QVariantList out;
    auto add = [&out](const QVariantMap &m) {
        const QString kind = m.value(u"body_case"_s).toString();
        if ((kind == "image"_L1 || kind == "video"_L1 || kind == "gif"_L1) && !m.value(u"revoked"_s).toBool())
            out << m;
    };
    // the entries' order, newest first or oldest first, as the source runs
    const bool descending = m_entries.size() > 1
        && m_entries.first().item.value(u"t_ms"_s).toLongLong() > m_entries.last().item.value(u"t_ms"_s).toLongLong();
    for (const Entry &e : m_entries) {
        if (e.item.value(u"body_case"_s).toString() == "album"_L1) {
            // an album's items are oldest first: turned to run with the rest
            const QVariantList items = e.item.value(u"album"_s).toMap().value(u"items"_s).toList();
            if (descending)
                for (auto it = items.crbegin(); it != items.crend(); ++it)
                    add(it->toMap());
            else
                for (const QVariant &v : items)
                    add(v.toMap());
        } else {
            add(e.item);
        }
    }
    if (descending)
        std::reverse(out.begin(), out.end());
    return out;
}
