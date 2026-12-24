#include "messagegroups.h"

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
};

QTEST_GUILESS_MAIN(TestMessageGroups)
#include "tst_messagegroups.moc"
