#include "merge.h"

#include <algorithm>
#include <limits>

namespace linked
{
namespace
{
constexpr qint64 kNever = std::numeric_limits<qint64>::max();

// bytes that compare in the order of v
QByteArray be64(quint64 v)
{
    QByteArray b(8, '\0');
    for (int i = 0; i < 8; ++i)
        b[i] = char((v >> (56 - 8 * i)) & 0xff);
    return b;
}
}

qint64 Merge::Source::oldest() const
{
    qint64 t = kNever;
    for (const Row &r : rows)
        t = std::min(t, r.ms);
    return t;
}

void Merge::put(int source, const QString &id, qint64 ms, const QByteArray &sort)
{
    m_sources[source].rows.insert(id, Row{ms, sort});
}

void Merge::remove(int source, const QString &id)
{
    m_sources[source].rows.remove(id);
}

void Merge::setState(int source, bool ready, bool more)
{
    m_sources[source].ready = ready;
    m_sources[source].more = more;
}

bool Merge::ready() const
{
    return std::all_of(m_sources.cbegin(), m_sources.cend(), [](const Source &s) { return s.ready || !s.more; });
}

bool Merge::exhausted() const
{
    return std::none_of(m_sources.cbegin(), m_sources.cend(), [](const Source &s) { return s.more; });
}

qint64 Merge::edge() const
{
    qint64 t = std::numeric_limits<qint64>::min();
    for (const Source &s : m_sources) {
        // (one with more to load and nothing loaded: all may be missing)
        if (s.more)
            t = std::max(t, s.oldest());
    }
    return t;
}

int Merge::behind() const
{
    int at = -1;
    qint64 t = std::numeric_limits<qint64>::min();
    for (int i = 0; i < m_sources.size(); ++i) {
        const Source &s = m_sources.at(i);
        if (!s.more)
            continue;
        const qint64 o = s.oldest();
        if (at < 0 || o > t) {
            at = i;
            t = o;
        }
    }
    return at;
}

QHash<QString, QByteArray> Merge::visible() const
{
    QHash<QString, QByteArray> out;
    const qint64 from = edge();
    for (int i = 0; i < m_sources.size(); ++i) {
        const Source &s = m_sources.at(i);
        for (auto it = s.rows.cbegin(); it != s.rows.cend(); ++it) {
            if (it->ms >= from)
                out.insert(it.key(), be64(quint64(it->ms)) + char(i) + it->sort);
        }
    }
    return out;
}

QString Merge::newest(int source, qint64 ms) const
{
    const auto &rows = m_sources.at(source).rows;
    auto best = rows.cend();
    for (auto it = rows.cbegin(); it != rows.cend(); ++it) {
        if (it->ms <= ms && (best == rows.cend() || it->ms > best->ms || (it->ms == best->ms && it->sort > best->sort)))
            best = it;
    }
    return best == rows.cend() ? QString() : best.key();
}

qint64 Merge::timeOf(const QString &id) const
{
    for (const Source &s : m_sources) {
        if (const auto it = s.rows.constFind(id); it != s.rows.cend())
            return it->ms;
    }
    return 0;
}
}
