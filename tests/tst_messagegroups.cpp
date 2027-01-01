#include "messagegroups.h"

#include <QDateTime>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;

namespace {

QVariantMap photo(const QString &id, qint64 t, const QString &sender = u"ala"_s, const QString &album = {})
{
    return {{u"id"_s, id}, {u"body_case"_s, u"image"_s}, {u"t_ms"_s, t}, {u"album_key"_s, album},
            {u"sender"_s, QVariantMap{{u"id"_s, sender}}}};
}

// rows as a View gives them
class Rows : public QAbstractListModel
{
public:
    QList<QVariantMap> rows;
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(rows.size()); }
    QVariant data(const QModelIndex &ix, int role) const override
    {
        const QVariantMap &m = rows.at(ix.row());
        return role == Qt::UserRole ? m.value(u"id"_s) : QVariant(m);
    }
    QHash<int, QByteArray> roleNames() const override { return {{Qt::UserRole, "rowId"}, {Qt::UserRole + 1, "item"}}; }
    void append(const QVariantMap &m)
    {
        beginInsertRows({}, int(rows.size()), int(rows.size()));
        rows << m;
        endInsertRows();
    }
    void prepend(const QVariantMap &m)
    {
        beginInsertRows({}, 0, 0);
        rows.prepend(m);
        endInsertRows();
    }
    void remove(int row)
    {
        beginRemoveRows({}, row, row);
        rows.removeAt(row);
        endRemoveRows();
    }
    void set(int row, const QVariantMap &m)
    {
        rows[row] = m;
        emit dataChanged(index(row), index(row));
    }
};

} // namespace

class TestMessageGroups : public QObject
{
    Q_OBJECT

    using Groups = QList<QList<int>>;

private Q_SLOTS:
    void keyedAlbums()
    {
        const QList<QVariantMap> rows{photo(u"1"_s, 0, u"ala"_s, u"A"_s), photo(u"2"_s, 0, u"ala"_s, u"A"_s),
                                      photo(u"3"_s, 0, u"ala"_s, u"B"_s), photo(u"4"_s, 0, u"jan"_s, u"B"_s)};
        QCOMPARE(MessageGroups::groups(rows, false), (Groups{{0, 1}, {2}, {3}}));
    }

    // one message's photos, all of the same time: newest first is last first
    void oneMoment()
    {
        Rows rows;
        for (int i = 9; i >= 0; --i)
            rows.rows << photo(QString::number(i), 1000);
        MessageGroups g;
        g.setSource(&rows);
        QCOMPARE(g.count(), 1);
        QCOMPARE(g.get(0).value(u"album_ids"_s).toStringList().first(), u"0"_s);
        QCOMPARE(g.get(0).value(u"album_ids"_s).toStringList().last(), u"9"_s);
        // the part's number, where there is one, decides
        rows.rows.clear();
        for (int i : {1, 10, 0, 2}) {
            QVariantMap p = photo(QString::number(i), 1000, u"ala"_s, u"A"_s);
            p[u"album_order"_s] = i;
            rows.rows << p;
        }
        MessageGroups h;
        h.setSource(&rows);
        QCOMPARE(h.get(0).value(u"album_ids"_s).toStringList(), (QStringList{u"0"_s, u"1"_s, u"2"_s, u"10"_s}));
    }

    void onTheirWay()
    {
        const auto mine = [](const QString &id, qint64 t, const char *status, const QString &album = {}) {
            QVariantMap m = photo(id, t, u"ja"_s, album);
            m[u"from_me"_s] = true;
            m[u"status"_s] = QString::fromLatin1(status);
            return m;
        };
        Rows rows;
        rows.rows = {mine(u"4"_s, 4, "MESSAGE_STATUS_PENDING"), mine(u"3"_s, 3, "MESSAGE_STATUS_PENDING", u"A"_s),
                     mine(u"2"_s, 2, "MESSAGE_STATUS_FAILED", u"A"_s), mine(u"1"_s, 1, "MESSAGE_STATUS_SENT", u"A"_s)};
        MessageGroups g;
        QSignalSpy spy(&g, &MessageGroups::pendingIdsChanged);
        g.setSource(&rows);
        QCOMPARE(g.count(), 2);
        QCOMPARE(g.pendingIds(), (QStringList{u"3"_s, u"4"_s}));
        QCOMPARE(g.failedIds(), (QStringList{u"2"_s}));
        QCOMPARE(spy.count(), 1);
    }

    void whatsAppRuns()
    {
        QList<QVariantMap> rows;
        for (int i = 0; i < 4; ++i)
            rows << photo(QString::number(i), i * 60'000);
        QCOMPARE(MessageGroups::groups(rows, true), (Groups{{0, 1, 2, 3}}));
        // only where the network does not say
        QCOMPARE(MessageGroups::groups(rows, false).size(), 4);
        // three are too few
        QCOMPARE(MessageGroups::groups(rows.mid(1), true).size(), 3);
        // more than a minute between two
        auto late = rows;
        late[3][u"t_ms"_s] = 180'001;
        QCOMPARE(MessageGroups::groups(late, true).size(), 4);
        // a caption makes a message of its own
        auto caption = rows;
        caption[1][u"text"_s] = u"look"_s;
        QCOMPARE(MessageGroups::groups(caption, true).size(), 4);
        // a deleted photo is no photo
        auto revoked = rows;
        revoked[2][u"revoked"_s] = true;
        QCOMPARE(MessageGroups::groups(revoked, true).size(), 4);
    }

    // photos already in the chat, one under another, on any network
    void longRuns()
    {
        const qint64 noon = QDateTime(QDate(2026, 12, 25), QTime(12, 0)).toMSecsSinceEpoch();
        QList<QVariantMap> rows;
        for (int i = 0; i < 6; ++i)
            rows << photo(QString::number(i), noon + i * 3'600'000);
        const Groups all{{0, 1, 2, 3, 4, 5}};
        QCOMPARE(MessageGroups::groups(rows, false), all);
        QCOMPARE(MessageGroups::groups(rows, true), all);
        // four are not more than four
        QCOMPARE(MessageGroups::groups(rows.mid(0, 4), false).size(), 4);
        // a text in between
        auto text = rows;
        text[3][u"body_case"_s] = u"text_body"_s;
        QCOMPARE(MessageGroups::groups(text, false).size(), 6);
        // someone else's
        auto other = rows;
        other[5][u"sender"_s] = QVariantMap{{u"id"_s, u"jan"_s}};
        QCOMPARE(MessageGroups::groups(other, false), (Groups{{0, 1, 2, 3, 4}, {5}}));
        // the next day
        auto day = rows;
        day[5][u"t_ms"_s] = noon + 86'400'000;
        QCOMPARE(MessageGroups::groups(day, false), (Groups{{0, 1, 2, 3, 4}, {5}}));
        // a real album beside them stays by itself
        auto album = rows;
        album << photo(u"6"_s, noon, u"ala"_s, u"A"_s) << photo(u"7"_s, noon, u"ala"_s, u"A"_s);
        QCOMPARE(MessageGroups::groups(album, false), (Groups{{0, 1, 2, 3, 4, 5}, {6, 7}}));
    }

    void albumRow()
    {
        Rows src;
        src.rows = {photo(u"b"_s, 20, u"ala"_s, u"A"_s), photo(u"a"_s, 10, u"ala"_s, u"A"_s)};
        src.rows[1][u"text"_s] = u"caption"_s;
        const auto thumb = [](int n, bool mine) {
            return QVariantList{QVariantMap{{u"emoji"_s, u"👍"_s}, {u"count"_s, n}, {u"mine"_s, mine}}};
        };
        src.rows[0][u"reaction_counts"_s] = thumb(1, false);
        src.rows[1][u"reaction_counts"_s] = thumb(2, true);
        MessageGroups g;
        g.setSource(&src);
        QCOMPARE(g.count(), 1);
        const QVariantMap album = g.get(0);
        QCOMPARE(album.value(u"body_case"_s).toString(), u"album"_s);
        QCOMPARE(album.value(u"id"_s).toString(), u"b"_s); // the newest
        QCOMPARE(album.value(u"album_ids"_s).toStringList(), (QStringList{u"a"_s, u"b"_s}));
        QCOMPARE(album.value(u"text"_s).toString(), u"caption"_s);
        const QVariantMap r = album.value(u"reaction_counts"_s).toList().value(0).toMap();
        QCOMPARE(r.value(u"count"_s).toInt(), 3);
        QVERIFY(r.value(u"mine"_s).toBool());
        QCOMPARE(g.indexOf(u"a"_s), 0);
        QCOMPARE(g.byId(u"a"_s).value(u"text"_s).toString(), u"caption"_s);
        QCOMPARE(g.indexOf(u"none"_s), -1);
    }

    void failedOnes()
    {
        const auto mine = [](const QString &id, qint64 t, const char *status, const QString &album = {}) {
            QVariantMap m = photo(id, t, u"me"_s, album);
            m[u"from_me"_s] = true;
            m[u"status"_s] = QLatin1String(status);
            return m;
        };
        Rows src;
        MessageGroups g;
        g.setSource(&src);
        QSignalSpy changed(&g, &MessageGroups::failedIdsChanged);
        // newest first, as the chat has them; two of an album's three failed
        src.append(mine(u"e"_s, 50, "MESSAGE_STATUS_FAILED"));
        src.append(mine(u"d"_s, 40, "MESSAGE_STATUS_SENT"));
        src.append(mine(u"c"_s, 30, "MESSAGE_STATUS_FAILED", u"A"_s));
        src.append(mine(u"b"_s, 20, "MESSAGE_STATUS_SENT", u"A"_s));
        src.append(mine(u"a"_s, 10, "MESSAGE_STATUS_FAILED", u"A"_s));
        QCOMPARE(g.count(), 3);
        QCOMPARE(g.failedIds(), (QStringList{u"a"_s, u"c"_s, u"e"_s}));
        // not someone else's
        QVariantMap other = photo(u"f"_s, 5);
        other[u"status"_s] = u"MESSAGE_STATUS_FAILED"_s;
        const auto before = changed.count();
        src.append(other);
        QCOMPARE(g.failedIds().size(), 3);
        QCOMPARE(changed.count(), before);
        // sent now
        src.rows[0][u"status"_s] = u"MESSAGE_STATUS_SENT"_s;
        emit src.dataChanged(src.index(0), src.index(0));
        QCOMPARE(g.failedIds(), (QStringList{u"a"_s, u"c"_s}));
        QCOMPARE(changed.count(), before + 1);
    }

    // a new message leaves the others' rows alone, or the chat would jump
    void insertKeepsTheRest()
    {
        Rows src;
        src.rows = {photo(u"1"_s, 0), photo(u"2"_s, 1)};
        MessageGroups g;
        g.setSource(&src);
        QSignalSpy reset(&g, &QAbstractItemModel::modelReset);
        QSignalSpy removed(&g, &QAbstractItemModel::rowsRemoved);
        QSignalSpy inserted(&g, &QAbstractItemModel::rowsInserted);
        src.append(photo(u"3"_s, 2));
        QCOMPARE(g.count(), 3);
        QCOMPARE(reset.count(), 0);
        QCOMPARE(removed.count(), 0);
        QCOMPARE(inserted.count(), 1);
        QCOMPARE(inserted.first().at(1).toInt(), 2);
    }

    static QVariantMap text(const QString &id, qint64 t, bool revoked = false)
    {
        return {{u"id"_s, id}, {u"body_case"_s, u"text_body"_s}, {u"t_ms"_s, t}, {u"revoked"_s, revoked}};
    }
    static QStringList idsOf(const MessageGroups &g)
    {
        QStringList out;
        for (int i = 0; i < g.count(); ++i)
            out << g.get(i).value(u"id"_s).toString() + (g.get(i).value(u"revoked"_s).toBool() ? u"!"_s : QString());
        return out;
    }

    // a bubble being deleted stays, in its place, until it is let go
    void heldWhileDeleted()
    {
        Rows rows;
        rows.rows = {text(u"d"_s, 4), text(u"c"_s, 3), text(u"b"_s, 2), text(u"a"_s, 1)};
        MessageGroups g;
        g.setSource(&rows);
        QSignalSpy unheld(&g, &MessageGroups::unheld);
        g.hold(u"c"_s);
        QCOMPARE(g.fate(u"c"_s), u"same"_s);
        rows.remove(1);
        QCOMPARE(idsOf(g), (QStringList{u"d"_s, u"c"_s, u"b"_s, u"a"_s}));
        QCOMPARE(g.fate(u"c"_s), u"gone"_s);
        // one comes in, and its neighbours go
        rows.prepend(text(u"e"_s, 5));
        rows.remove(1);
        QCOMPARE(idsOf(g), (QStringList{u"e"_s, u"c"_s, u"b"_s, u"a"_s}));
        QCOMPARE(unheld.count(), 0);
        g.release(u"c"_s);
        QCOMPARE(idsOf(g), (QStringList{u"e"_s, u"b"_s, u"a"_s}));
        QCOMPARE(unheld.count(), 1);

        // the newest; one more after it meanwhile
        g.hold(u"e"_s);
        rows.remove(0);
        rows.prepend(text(u"f"_s, 6));
        QCOMPARE(idsOf(g), (QStringList{u"f"_s, u"e"_s, u"b"_s, u"a"_s}));
        g.release(u"e"_s);
        QCOMPARE(idsOf(g), (QStringList{u"f"_s, u"b"_s, u"a"_s}));
    }

    // let go before the network has answered: gone once it has
    void heldUntilAnswered()
    {
        Rows rows;
        rows.rows = {text(u"b"_s, 2), text(u"a"_s, 1)};
        MessageGroups g;
        g.setSource(&rows);
        g.hold(u"b"_s);
        g.release(u"b"_s);
        QCOMPARE(idsOf(g), (QStringList{u"b"_s, u"a"_s}));
        rows.remove(0);
        QCOMPARE(idsOf(g), (QStringList{u"a"_s}));
        // refused: it is back as it is
        QSignalSpy unheld(&g, &MessageGroups::unheld);
        g.hold(u"a"_s);
        g.release(u"a"_s, true);
        QCOMPARE(unheld.count(), 1);
        QCOMPARE(idsOf(g), (QStringList{u"a"_s}));
    }

    // deleted for everyone, some networks leave a mark
    void heldThenRevoked()
    {
        Rows rows;
        rows.rows = {text(u"b"_s, 2), text(u"a"_s, 1)};
        MessageGroups g;
        g.setSource(&rows);
        g.hold(u"b"_s);
        rows.set(0, text(u"b"_s, 2, true));
        QCOMPARE(idsOf(g), (QStringList{u"b"_s, u"a"_s}));
        QCOMPARE(g.fate(u"b"_s), u"revoked"_s);
        QSignalSpy removed(&g, &QAbstractItemModel::rowsRemoved);
        g.release(u"b"_s);
        QCOMPARE(idsOf(g), (QStringList{u"b!"_s, u"a"_s}));
        QCOMPARE(removed.count(), 0);
    }

    // the marks of deleted messages left out: one's own goes as if for good
    void marksHidden()
    {
        Rows rows;
        rows.rows = {text(u"c"_s, 3), text(u"b"_s, 2, true), text(u"a"_s, 1)};
        MessageGroups g;
        g.setSource(&rows);
        QCOMPARE(idsOf(g), (QStringList{u"c"_s, u"b!"_s, u"a"_s}));
        g.setHideDeleted(true);
        QCOMPARE(idsOf(g), (QStringList{u"c"_s, u"a"_s}));
        g.hold(u"c"_s);
        rows.set(0, text(u"c"_s, 3, true));
        QCOMPARE(g.fate(u"c"_s), u"gone"_s);
        QCOMPARE(idsOf(g), (QStringList{u"c"_s, u"a"_s}));
        g.release(u"c"_s);
        QCOMPARE(idsOf(g), (QStringList{u"a"_s}));
        g.setHideDeleted(false);
        QCOMPARE(idsOf(g), (QStringList{u"c!"_s, u"b!"_s, u"a"_s}));
    }

    // an album goes file by file; it is one bubble all the while
    void heldAlbum()
    {
        Rows rows;
        rows.rows = {text(u"z"_s, 9), photo(u"3"_s, 3, u"ala"_s, u"A"_s), photo(u"2"_s, 2, u"ala"_s, u"A"_s),
                     photo(u"1"_s, 1, u"ala"_s, u"A"_s), text(u"a"_s, 0)};
        MessageGroups g;
        g.setSource(&rows);
        QCOMPARE(g.count(), 3);
        g.hold(u"3"_s);
        rows.remove(1);
        QCOMPARE(idsOf(g), (QStringList{u"z"_s, u"3"_s, u"a"_s}));
        g.release(u"3"_s);
        QCOMPARE(g.count(), 3);
        rows.remove(1);
        rows.remove(1);
        QCOMPARE(idsOf(g), (QStringList{u"z"_s, u"a"_s}));
    }

    void seams()
    {
        using G = MessageGroups;
        const qint64 noon = QDateTime(QDate(2026, 12, 31), QTime(12, 0)).toMSecsSinceEpoch(), min = 60 * 1000;
        const auto of = [](const QString &id, qint64 t, const QString &sender = u"ala"_s) {
            QVariantMap m = text(id, t);
            m[u"sender"_s] = QVariantMap{{u"id"_s, sender}};
            return m;
        };
        Rows rows;
        // newest first: a day later; late; another's; two of one run
        rows.rows = {of(u"e"_s, noon + 24 * 60 * min), of(u"d"_s, noon + 8 * min), of(u"c"_s, noon + 2 * min, u"jan"_s),
                     of(u"b"_s, noon + min), of(u"a"_s, noon)};
        MessageGroups g;
        g.setSource(&rows);
        QCOMPARE(g.seams(4), int(G::NewDay | G::GoesOn));
        QCOMPARE(g.seams(3), int(G::Continued));
        QCOMPARE(g.seams(2), 0);
        QCOMPARE(g.seams(1), 0);
        QCOMPARE(g.seams(0), int(G::NewDay));
        QCOMPARE(g.seams(9), 0);
        // an older one of the same day and run loads
        rows.append(of(u"0"_s, noon - min));
        QCOMPARE(g.seams(4), int(G::Continued | G::GoesOn));
        QCOMPARE(g.seams(5), int(G::NewDay | G::GoesOn));
    }
};

QTEST_GUILESS_MAIN(TestMessageGroups)
#include "tst_messagegroups.moc"
