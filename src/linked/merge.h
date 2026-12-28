// Several chats' messages as one, in the order they were sent. Each chat (a
// source) is loaded from its newest message back, a page at a time, and one
// person may write a hundred a day here and one a year there: so only what is
// surely complete is shown, down to the moment before which some source has
// more that isn't loaded yet. Going further back loads that source first.
//
// Only the order and what may be shown; the messages themselves are kept by
// who asks (linkedchats.cpp).
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>

namespace linked
{
class Merge
{
public:
    explicit Merge(int sources = 0) : m_sources(sources) { }

    int sources() const { return int(m_sources.size()); }

    // a message of a source: when it was sent, and its place among the
    // source's own (bytes, ascending)
    void put(int source, const QString &id, qint64 ms, const QByteArray &sort);
    void remove(int source, const QString &id);
    QStringList idsOf(int source) const { return m_sources.at(source).rows.keys(); }

    // ready: the page asked for is there; more: there are older ones to load.
    // A source that can't be reached (more false) holds nobody back
    void setState(int source, bool ready, bool more);
    bool ready() const;
    // nothing older anywhere
    bool exhausted() const;

    // the source to load older messages from, for more to be shown: the one
    // whose oldest message is the newest; -1 when none has any
    int behind() const;

    // id -> its place in the whole (bytes, ascending)
    QHash<QString, QByteArray> visible() const;
    // the source's newest message not after ms; empty when there is none
    QString newest(int source, qint64 ms) const;
    qint64 timeOf(const QString &id) const;

private:
    struct Row {
        qint64 ms = 0;
        QByteArray sort;
    };
    struct Source {
        QHash<QString, Row> rows;
        bool ready = false;
        bool more = true;
        qint64 oldest() const;
    };
    // before this moment something may be missing
    qint64 edge() const;
    QList<Source> m_sources;
};
}
