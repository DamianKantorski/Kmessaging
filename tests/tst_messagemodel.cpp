// The models a chat is drawn from: View (what the networks send, src/view.cpp)
// and MessageGroups over it (albums folded). Each under QAbstractItemModelTester,
// which looks at every insertion, removal and change as it happens.
#include "rig.h"

#include "messagegroups.h"
#include "whatevr/v2/frame.pb.h"

#include <QRandomGenerator>

#include <map>

namespace v2 = whatevr::v2;

namespace {

void put(v2::ViewUpdate &u, const std::string &id, const std::string &sort, const std::string &text = "x", bool photo = false)
{
    auto *up = u.add_changes()->mutable_upsert();
    up->set_id(id);
    up->set_sort(sort);
    auto *m = up->mutable_message();
    m->set_id(id);
    m->mutable_sender()->set_id("anna");
    m->set_t_ms(1000);
    if (photo) {
        m->mutable_image()->mutable_media()->set_mime("image/png");
    } else {
        m->set_text(text);
        m->mutable_text_body();
    }
}

void take(v2::ViewUpdate &u, const std::string &id, const std::string &replacedBy = {})
{
    auto *rm = u.add_changes()->mutable_remove();
    rm->set_id(id);
    if (!replacedBy.empty())
        rm->set_replaced_by(replacedBy);
}

struct Watched {
    View view;
    QAbstractItemModelTester tester{&view, QAbstractItemModelTester::FailureReportingMode::QtTest};
    QSignalSpy inserted{&view, &QAbstractItemModel::rowsInserted};
    QSignalSpy removed{&view, &QAbstractItemModel::rowsRemoved};
    QSignalSpy changed{&view, &QAbstractItemModel::dataChanged};
    QSignalSpy reset{&view, &QAbstractItemModel::modelReset};
    QSignalSpy count{&view, &View::countChanged};

    void clear()
    {
        for (QSignalSpy *s : {&inserted, &removed, &changed, &reset, &count})
            s->clear();
    }
    QStringList ids() const
    {
        QStringList out;
        for (int i = 0; i < view.count(); ++i)
            out << view.data(view.index(i), View::IdRole).toString();
        return out;
    }
};

} // namespace

class TestMessageModel : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void rolesAndBounds()
    {
        Watched w;
        v2::ViewUpdate u;
        put(u, "a", "1", "hello");
        put(u, "b", "2");
        w.view.applyUpdate(u);
        QCOMPARE(w.view.rowCount(), 2);
        QCOMPARE(qobject_cast<QAbstractItemModel *>(&w.view)->columnCount(), 1);
        QCOMPARE(w.view.rowCount(w.view.index(0)), 0); // a list: nothing under a row
        QCOMPARE(w.view.roleNames(), (QHash<int, QByteArray>{{View::IdRole, "rowId"}, {View::ItemRole, "item"}, {View::IndexRole, "rowIndex"}}));
        QCOMPARE(w.view.data(w.view.index(0), View::IdRole).toString(), u"a"_s);
        QCOMPARE(w.view.data(w.view.index(0), View::ItemRole).toMap().value(u"text"_s).toString(), u"hello"_s);
        QCOMPARE(w.view.data(w.view.index(1), View::IndexRole).toInt(), 1);
        QVERIFY(!w.view.data({}, View::IdRole).isValid());
        QVERIFY(!w.view.data(w.view.index(0), Qt::DisplayRole).isValid());
        QVERIFY(w.view.get(-1).isEmpty() && w.view.get(2).isEmpty());
        QCOMPARE(w.view.indexOf(u"none"_s), -1);
    }

    // each change as what it is, so a list keeps its place
    void signalsOfEachChange()
    {
        Watched w;
        v2::ViewUpdate u;
        put(u, "b", "2");
        put(u, "a", "1");
        put(u, "c", "3");
        w.view.applyUpdate(u);
        QCOMPARE(w.ids(), (QStringList{u"a"_s, u"b"_s, u"c"_s}));
        QCOMPARE(w.inserted.size(), 3);
        QCOMPARE(w.reset.size(), 0);
        QCOMPARE(w.count.size(), 1); // once for all of it

        // edited: the same row
        w.clear();
        u.Clear();
        put(u, "b", "2", "edited");
        w.view.applyUpdate(u);
        QCOMPARE(w.changed.size(), 1);
        QCOMPARE(w.changed[0][0].toModelIndex().row(), 1);
        QCOMPARE(w.inserted.size() + w.removed.size() + w.reset.size() + w.count.size(), 0);
        QCOMPARE(w.view.byId(u"b"_s).value(u"text"_s).toString(), u"edited"_s);

        // another place: sent again, so the newest now
        w.clear();
        u.Clear();
        put(u, "a", "4");
        w.view.applyUpdate(u);
        QCOMPARE(w.ids(), (QStringList{u"b"_s, u"c"_s, u"a"_s}));
        QCOMPARE(w.removed.size(), 1);
        QCOMPARE(w.inserted.size(), 1);
        QCOMPARE(w.count.size(), 0);

        // gone, gone again (nothing), and back
        w.clear();
        u.Clear();
        take(u, "c");
        w.view.applyUpdate(u);
        w.view.applyUpdate(u);
        QCOMPARE(w.removed.size(), 1);
        QCOMPARE(w.ids(), (QStringList{u"b"_s, u"a"_s}));
        u.Clear();
        put(u, "c", "3", "back");
        w.view.applyUpdate(u);
        QCOMPARE(w.ids(), (QStringList{u"b"_s, u"c"_s, u"a"_s}));
        QCOMPARE(w.view.byId(u"c"_s).value(u"text"_s).toString(), u"back"_s);
    }

    // the same message twice in one change is one row, as it was last
    void twiceInOneChange()
    {
        Watched w;
        v2::ViewUpdate u;
        put(u, "a", "1", "first");
        put(u, "a", "1", "second");
        put(u, "a", "2", "third");
        w.view.applyUpdate(u);
        QCOMPARE(w.view.count(), 1);
        QCOMPARE(w.view.get(0).value(u"text"_s).toString(), u"third"_s);
        u.Clear();
        put(u, "x", "1");
        take(u, "x");
        w.view.applyUpdate(u);
        QCOMPARE(w.view.count(), 1);
    }

    void replaced()
    {
        Watched w;
        QSignalSpy spy(&w.view, &View::replaced);
        v2::ViewUpdate u;
        put(u, "old", "1");
        w.view.applyUpdate(u);
        u.Clear();
        take(u, "old", "new");
        put(u, "new", "1");
        w.view.applyUpdate(u);
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy[0], (QVariantList{u"old"_s, u"new"_s}));
        QCOMPARE(w.ids(), QStringList{u"new"_s});
    }

    // bytes as they are: zeros inside, and 0x80 after 0x7f. The same moment:
    // by id, always the same way
    void order()
    {
        Watched w;
        v2::ViewUpdate u;
        put(u, "high", std::string("\x80\x00", 2));
        put(u, "zero1", std::string("\x00\x01", 2));
        put(u, "zero", std::string("\x00", 1));
        put(u, "low", "\x7f");
        put(u, "same2", "\x7f");
        w.view.applyUpdate(u);
        const QStringList up{u"zero"_s, u"zero1"_s, u"low"_s, u"same2"_s, u"high"_s};
        QCOMPARE(w.ids(), up);
        w.view.setDescending(true);
        QCOMPARE(w.ids(), QStringList(up.crbegin(), up.crend()));
        QCOMPARE(w.view.indexOf(u"zero"_s), 4);
        u.Clear();
        put(u, "between", "\x7e");
        w.view.applyUpdate(u);
        QCOMPARE(w.view.indexOf(u"between"_s), 3);
    }

    // a history sync: one reset, not hundreds of insertions
    void manyAtOnce()
    {
        Watched w;
        v2::ViewUpdate u;
        for (int i = 0; i < 200; ++i)
            put(u, "m" + std::to_string(1000 + i), std::to_string(1000 + i));
        w.view.applyUpdate(u);
        QCOMPARE(w.view.count(), 200);
        QCOMPARE(w.reset.size(), 1);
        QCOMPARE(w.inserted.size(), 0);
        w.clear();
        u.Clear();
        u.set_reset(true);
        put(u, "only", "1");
        w.view.applyUpdate(u);
        QCOMPARE(w.ids(), QStringList{u"only"_s});
        QCOMPARE(w.reset.size(), 1);
        QCOMPARE(w.count.size(), 1);
    }

    // another chat is another list: nothing of the old one under it, not for a moment
    void anotherChat()
    {
        Watched w;
        w.view.setParams({{u"chat_id"_s, u"wa:r1"_s}});
        v2::ViewUpdate u;
        put(u, "a", "1");
        w.view.applyUpdate(u);
        connect(&w.view, &View::paramsChanged, &w.view, [&] { /* QML reads it here */ (void)w.view.count(); });
        w.clear();
        w.view.setParams({{u"chat_id"_s, u"wa:r2"_s}});
        QCOMPARE(w.view.count(), 0);
        QCOMPARE(w.reset.size(), 1);
        QVERIFY(w.view.byId(u"a"_s).isEmpty());
    }

    // thousands of changes in any order, against a plain map: the same rows,
    // and the albums over them in step (each with Qt's checks of a model)
    void anyOrder_data()
    {
        QTest::addColumn<quint32>("seed");
        for (quint32 s = 1; s <= 8; ++s)
            QTest::addRow("%u", s) << s;
    }
    void anyOrder()
    {
        QFETCH(quint32, seed);
        QRandomGenerator rnd(seed);
        Watched w;
        w.view.setDescending(true); // newest first, as a chat has it
        MessageGroups groups;
        QAbstractItemModelTester tester(&groups, QAbstractItemModelTester::FailureReportingMode::QtTest);
        groups.setService(u"whatsapp"_s);
        groups.setSource(&w.view);

        std::map<std::string, std::string> rows; // id -> sort
        for (int step = 0; step < 400; ++step) {
            v2::ViewUpdate u;
            if (rnd.bounded(60) == 0) {
                u.set_reset(true);
                rows.clear();
            }
            const int n = rnd.bounded(40) == 0 ? 80 : 1 + rnd.bounded(4);
            for (int i = 0; i < n; ++i) {
                const std::string id = "m" + std::to_string(rnd.bounded(60));
                if (rnd.bounded(3) == 0) {
                    take(u, id);
                    rows.erase(id);
                } else {
                    const std::string sort = std::to_string(100 + rnd.bounded(40));
                    put(u, id, sort, "t", rnd.bounded(2));
                    rows[id] = sort;
                }
            }
            w.view.applyUpdate(u);

            std::vector<std::pair<std::string, std::string>> want;
            for (const auto &[id, sort] : rows)
                want.emplace_back(sort, id);
            std::sort(want.rbegin(), want.rend());
            QCOMPARE(w.view.count(), int(want.size()));
            for (int i = 0; i < w.view.count(); ++i)
                QCOMPARE(w.view.data(w.view.index(i), View::IdRole).toString().toStdString(), want[size_t(i)].second);
            // every message is in one entry, and can be found
            for (const auto &[id, sort] : rows)
                QVERIFY(groups.indexOf(QString::fromStdString(id)) >= 0);
            QVERIFY(groups.count() <= w.view.count());
        }
    }
};

QTEST_MAIN(TestMessageModel)
#include "tst_messagemodel.moc"
