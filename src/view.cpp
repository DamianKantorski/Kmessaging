#include "view.h"
#include "session/session.h"

#include "bridge/bridge.h"
#include "linked/linkedchats.h"

#include "service.h"
#include "pbconvert.h"

#include "whatevr/v2/frame.pb.h"

#include <QLoggingCategory>

#include <algorithm>

Q_LOGGING_CATEGORY(lcView, "whatevr.view", QtWarningMsg)

namespace v2 = whatevr::v2;

namespace {
QVariantMap itemOf(const v2::Upsert &u)
{
    const auto *r = u.GetReflection();
    const auto *o = u.GetDescriptor()->FindOneofByName("item");
    const auto *f = r->GetOneofFieldDescriptor(u, o);
    if (!f)
        return {};
    return pb::toVariant(r->GetMessage(u, f));
}
} // namespace

View::View(QObject *parent)
    : QAbstractListModel(parent)
{
}

View::~View()
{
    dropSubscription();
}

void View::componentComplete()
{
    m_complete = true;
    QStringList names{QString(Service::telegram)};
    if (Bridges *b = Bridges::instance())
        names += b->names();
    names += QString(SessionClient::name);
    names += QString(LinkedChats::name);
    for (const QString &name : std::as_const(names)) {
        if (Service *s = Service::byName(name))
            connect(s, &Service::serviceConnectedChanged, this, [this, s] {
                if (source() == s)
                    onServiceConnectedChanged();
            });
    }
    resubscribe();
}

void View::onServiceConnectedChanged()
{
    Service *s = source();
    if (s && reachable(s)) {
        resubscribe();
    } else {
        // (let go of too: a service that lives on would go on feeding it)
        dropSubscription();
        if (m_ready) {
            m_ready = false;
            Q_EMIT readyChanged();
        }
    }
}

bool View::reachable(const Service *s) const
{
    return s->isConnected();
}

Service *View::source() const
{
    return Service::byName(m_service.isEmpty() ? Service::nameForParams(m_params) : m_service);
}

void View::setService(const QString &s)
{
    if (m_service == s)
        return;
    m_service = s;
    Q_EMIT serviceChanged();
    beginResetModel();
    m_rows.clear();
    m_sortOf.clear();
    endResetModel();
    Q_EMIT countChanged();
    Q_EMIT objectChanged();
    resubscribe();
}

void View::setView(const QString &v)
{
    if (m_view == v)
        return;
    m_view = v;
    Q_EMIT viewChanged();
    resubscribe();
}

void View::setParams(const QVariantMap &p)
{
    if (m_params == p)
        return;
    m_params = p;
    Q_EMIT paramsChanged();
    // a different chat is a different view: never show the old rows under it
    beginResetModel();
    m_rows.clear();
    m_sortOf.clear();
    endResetModel();
    Q_EMIT countChanged();
    Q_EMIT objectChanged();
    resubscribe();
}

void View::setLimit(int l)
{
    if (m_limit == l)
        return;
    m_limit = l;
    Q_EMIT limitChanged();
    resubscribe();
}

void View::setDescending(bool d)
{
    if (m_desc == d)
        return;
    beginResetModel();
    m_desc = d;
    std::reverse(m_rows.begin(), m_rows.end());
    endResetModel();
    Q_EMIT descendingChanged();
}

void View::setEnabled(bool e)
{
    if (m_enabled == e)
        return;
    m_enabled = e;
    Q_EMIT enabledChanged();
    if (e)
        resubscribe();
    else
        dropSubscription();
}

void View::dropSubscription()
{
    if (m_sub) {
        if (m_subService)
            m_subService->unsubscribe(m_sub);
        m_sub = 0;
    }
    m_subService = nullptr;
}

void View::resubscribe()
{
    if (!m_complete || m_view.isEmpty())
        return;
    dropSubscription();
    if (m_ready) {
        m_ready = false;
        Q_EMIT readyChanged();
    }
    m_extending = false;
    m_hadStale = false;
    m_stale.clear();
    if (!m_enabled)
        return;
    Service *c = source();
    if (!c || !reachable(c))
        return;
    // whatever we hold now is stale until the new window says otherwise
    m_stale = QSet<QString>(m_sortOf.keyBegin(), m_sortOf.keyEnd());
    m_hadStale = !m_stale.isEmpty();
    m_window = m_limit;
    m_extending = false;
    m_subService = c;
    c->subscribe(this, m_view, m_params, uint(m_limit));
}

void View::subscribed(quint64 sub, const QString &anchorId)
{
    m_sub = sub;
    if (m_anchorId != anchorId) {
        m_anchorId = anchorId;
        Q_EMIT anchorIdChanged();
    }
}

void View::subscribeFailed(const QString &code, const QString &message)
{
    Q_EMIT failed(code, message);
}

int View::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant View::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &r = m_rows.at(index.row());
    switch (role) {
    case IdRole: return r.id;
    case ItemRole: return r.item;
    case IndexRole: return index.row();
    }
    return {};
}

QHash<int, QByteArray> View::roleNames() const
{
    return {{IdRole, "rowId"}, {ItemRole, "item"}, {IndexRole, "rowIndex"}};
}

QVariantMap View::object() const
{
    return m_rows.isEmpty() ? QVariantMap() : m_rows.first().item;
}

QVariantMap View::get(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return {};
    return m_rows.at(row).item;
}

QVariantMap View::byId(const QString &id) const
{
    const int i = find(id);
    return i < 0 ? QVariantMap() : m_rows.at(i).item;
}

int View::indexOf(const QString &id) const
{
    return find(id);
}

int View::unreadTotal() const
{
    static const QString unread = QStringLiteral("unread");
    static const QString marked = QStringLiteral("marked_unread");
    static const QString muted = QStringLiteral("muted");
    int n = 0;
    for (const Row &r : m_rows) {
        if (r.item.value(muted).toBool())
            continue;
        const int u = r.item.value(unread).toInt();
        n += u > 0 ? u : (r.item.value(marked).toBool() ? 1 : 0);
    }
    return n;
}

void View::extendOlder(int count)
{
    Service *c = m_subService;
    if (!c || !m_sub || m_extending || count <= 0)
        return;
    m_extending = true;
    m_window += count;
    c->extend(m_sub, uint(count), true);
    Q_EMIT readyChanged();
}

void View::extendNewer(int count)
{
    Service *c = m_subService;
    if (!c || !m_sub || m_extending || count <= 0)
        return;
    m_extending = true;
    m_window += count;
    c->extend(m_sub, uint(count), false);
    Q_EMIT readyChanged();
}

// ascending: (sort, id) bytewise; descending flips it
bool View::before(const Row &a, const QByteArray &sort, const QString &id) const
{
    const int c = std::memcmp(a.sort.constData(), sort.constData(), size_t(std::min(a.sort.size(), sort.size())));
    int cmp = c != 0 ? c : (a.sort.size() < sort.size() ? -1 : (a.sort.size() > sort.size() ? 1 : 0));
    if (cmp == 0)
        cmp = a.id.compare(id);
    return m_desc ? cmp > 0 : cmp < 0;
}

int View::lowerBound(const QByteArray &sort, const QString &id) const
{
    int lo = 0;
    int hi = int(m_rows.size());
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (before(m_rows.at(mid), sort, id))
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

int View::find(const QString &id) const
{
    auto it = m_sortOf.constFind(id);
    if (it == m_sortOf.constEnd())
        return -1;
    const int i = lowerBound(it.value(), id);
    if (i < m_rows.size() && m_rows.at(i).id == id)
        return i;
    return -1;
}

void View::applyUpdate(const v2::ViewUpdate &u)
{
    qCDebug(lcView) << m_view << "sub" << u.sub() << "changes" << u.changes_size() << "reset" << u.reset()
                    << "ready" << u.has_ready();
    Q_EMIT aboutToUpdate();
    const int oldCount = int(m_rows.size());
    const QVariantMap oldObject = object();
    // a big batch (history sync, a fold, a reset) is cheaper as one reset
    const bool bulk = u.reset() || u.changes_size() > 64;

    if (bulk)
        beginResetModel();
    if (u.reset()) {
        m_rows.clear();
        m_sortOf.clear();
        m_stale.clear();
        m_hadStale = false;
    }

    for (const auto &ch : u.changes()) {
        if (ch.has_upsert()) {
            const auto &up = ch.upsert();
            const QString id = pb::qstr(up.id());
            const QByteArray sort(up.sort().data(), qsizetype(up.sort().size()));
            QVariantMap item = itemOf(up);
            m_stale.remove(id);
            const int at = find(id);
            if (at >= 0 && m_rows.at(at).sort == sort) {
                m_rows[at].item = item;
                Q_EMIT rowUpdated(id, item);
                if (!bulk) {
                    const QModelIndex mi = index(at);
                    Q_EMIT dataChanged(mi, mi);
                }
                continue;
            }
            if (at >= 0) {
                if (!bulk)
                    beginRemoveRows({}, at, at);
                m_rows.removeAt(at);
                if (!bulk)
                    endRemoveRows();
            }
            const int pos = lowerBound(sort, id);
            if (!bulk)
                beginInsertRows({}, pos, pos);
            m_rows.insert(pos, Row{id, sort, item});
            m_sortOf.insert(id, sort);
            if (!bulk)
                endInsertRows();
            if (at < 0)
                Q_EMIT rowInserted(id, item);
            else
                Q_EMIT rowUpdated(id, item);
        } else if (ch.has_remove()) {
            const auto &rm = ch.remove();
            const QString id = pb::qstr(rm.id());
            const int at = find(id);
            if (at >= 0) {
                if (!bulk)
                    beginRemoveRows({}, at, at);
                m_rows.removeAt(at);
                m_sortOf.remove(id);
                if (!bulk)
                    endRemoveRows();
                Q_EMIT rowRemoved(id);
            }
            if (!rm.replaced_by().empty())
                Q_EMIT replaced(id, pb::qstr(rm.replaced_by()));
        }
    }

    if (u.has_ready()) {
        // rows we held from before a resubscribe that the new window lacks
        if (m_hadStale) {
            for (const QString &id : std::as_const(m_stale)) {
                const int at = find(id);
                if (at < 0)
                    continue;
                if (!bulk)
                    beginRemoveRows({}, at, at);
                m_rows.removeAt(at);
                m_sortOf.remove(id);
                if (!bulk)
                    endRemoveRows();
            }
            m_stale.clear();
            m_hadStale = false;
        }
    }

    if (bulk)
        endResetModel();

    if (u.has_ready()) {
        m_ready = true;
        m_extending = false;
        m_exhausted = u.ready().exhausted();
        // (what was asked for beyond the end is not there: it would count
        // against how much the window may hold, once there is more)
        if (m_exhausted)
            m_window = std::max(m_limit, int(m_rows.size()));
        Q_EMIT readyChanged();
    }
    if (oldCount != m_rows.size())
        Q_EMIT countChanged();
    if (object() != oldObject)
        Q_EMIT objectChanged();
    Q_EMIT updated();
}
