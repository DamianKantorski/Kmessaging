// A chat's history as it is put together from pages, live messages, edits and
// deletions, in whatever order they come (src/bridge/bridge.cpp, src/view.cpp).
#include "rig.h"

class TestMessageHistory : public QObject
{
    Q_OBJECT

    // the newest three of a chat, and what is asked for next
    static View *open(Rig &r, const QJsonArray &first, bool more = true)
    {
        View *v = r.messages();
        r.reply(r.asked(u"history"_s), Rig::page(first, more));
        return v;
    }

private Q_SLOTS:
    // page after page, until there is none
    void backwards()
    {
        Rig r;
        r.up();
        View *v = open(r, {message(u"6"_s, 60), message(u"5"_s, 50), message(u"4"_s, 40)});
        QCOMPARE(Rig::ids(v), (QStringList{u"4"_s, u"5"_s, u"6"_s}));
        QVERIFY(v->ready() && !v->exhausted());

        v->extendOlder(3);
        v->extendOlder(3); // (asked once until it is there)
        QVERIFY(v->extending());
        const Asked a = r.asked(u"history"_s);
        QCOMPARE(a.params["before"_L1].toString(), u"4"_s);
        QCOMPARE(a.params["limit"_L1].toInt(), 3);
        QVERIFY(r.nothingAsked(u"history"_s));
        r.reply(a, Rig::page({message(u"3"_s, 30), message(u"2"_s, 20)}, true));
        QCOMPARE(Rig::ids(v), (QStringList{u"2"_s, u"3"_s, u"4"_s, u"5"_s, u"6"_s}));
        QVERIFY(!v->extending());

        v->extendOlder(3);
        const Asked b = r.asked(u"history"_s);
        QCOMPARE(b.params["before"_L1].toString(), u"2"_s);
        r.reply(b, Rig::page({message(u"1"_s, 10)}, false));
        QCOMPARE(Rig::ids(v).first(), u"1"_s);
        QVERIFY(v->exhausted());
    }

    // pages that overlap, a message that comes twice: one row each
    void overlapping()
    {
        Rig r;
        r.up();
        View *v = open(r, {message(u"4"_s, 40), message(u"3"_s, 30)});
        v->extendOlder(3);
        r.reply(r.asked(u"history"_s), Rig::page({message(u"4"_s, 40), message(u"3"_s, 30), message(u"2"_s, 20), message(u"2"_s, 20)}, true));
        QCOMPARE(Rig::ids(v), (QStringList{u"2"_s, u"3"_s, u"4"_s}));
        r.update(u"event"_s, {{"event"_L1, message(u"3"_s, 30, u"again"_s)}});
        QCOMPARE(v->count(), 3);
    }

    // several of one millisecond (the photos of one message): as they were stored
    void oneMoment()
    {
        Rig r;
        r.up();
        View *v = open(r, {message(u"z"_s, 50, u"b"_s, 7), message(u"a"_s, 50, u"c"_s, 9), message(u"m"_s, 50, u"a"_s, 8)});
        QCOMPARE(Rig::ids(v), (QStringList{u"z"_s, u"m"_s, u"a"_s}));
        r.update(u"event"_s, {{"event"_L1, message(u"b"_s, 50, u"d"_s, 10)}});
        QCOMPARE(Rig::ids(v).last(), u"b"_s);
    }

    void lateAndOutOfOrder()
    {
        Rig r;
        r.up();
        View *v = open(r, {message(u"5"_s, 50), message(u"2"_s, 20)}, false);
        for (const auto &[id, ts] : {std::pair(u"7"_s, 70), std::pair(u"3"_s, 30), std::pair(u"6"_s, 60), std::pair(u"4"_s, 40)})
            r.update(u"event"_s, {{"event"_L1, message(id, ts)}});
        QCOMPARE(Rig::ids(v), (QStringList{u"2"_s, u"3"_s, u"4"_s, u"5"_s, u"6"_s, u"7"_s}));
    }

    // an edit changes the row it is of; a deleted one says nothing of what it
    // was, not through an edit that comes after either
    void editedAndDeleted()
    {
        Rig r;
        r.up();
        View *v = open(r, {message(u"2"_s, 20), message(u"1"_s, 10)});
        QJsonObject e = message(u"1"_s, 10);
        e["edited"_L1] = QJsonObject{{"msgtype"_L1, u"m.text"_s}, {"body"_L1, u"better"_s}};
        r.update(u"event"_s, {{"event"_L1, e}});
        QCOMPARE(v->count(), 2);
        QVariantMap row = v->byId(r.client->messageKey(u"r1"_s, u"1"_s));
        QCOMPARE(row.value(u"text"_s).toString(), u"better"_s);
        QVERIFY(row.value(u"edited"_s).toBool());

        e["redacted"_L1] = true;
        r.update(u"event"_s, {{"event"_L1, e}});
        row = v->byId(r.client->messageKey(u"r1"_s, u"1"_s));
        QVERIFY(row.value(u"revoked"_s).toBool());
        QCOMPARE(row.value(u"text"_s).toString(), QString());
        QCOMPARE(row.value(u"fallback"_s).toString(), QString());

        // deleted for me: no row at all, and again without harm
        r.update(u"event_removed"_s, {{"room"_L1, u"r1"_s}, {"event"_L1, u"1"_s}});
        r.update(u"event_removed"_s, {{"room"_L1, u"r1"_s}, {"event"_L1, u"1"_s}});
        QCOMPARE(Rig::ids(v), QStringList{u"2"_s});
    }

    // older ones came from the phone while the newest are read: the window
    // stays as it is, there is only more to scroll to
    void olderArriveMeanwhile()
    {
        Rig r;
        r.up();
        View *v = open(r, {message(u"6"_s, 60), message(u"5"_s, 50)}, false);
        QVERIFY(v->exhausted());
        QSignalSpy reset(v, &QAbstractItemModel::modelReset);
        r.update(u"history"_s, {{"room"_L1, u"r1"_s}, {"until"_L1, 50}});
        QVERIFY(!v->exhausted());
        QVERIFY(r.nothingAsked(u"history"_s));
        // missed ones among those shown: read again
        r.update(u"history"_s, {{"room"_L1, u"r1"_s}, {"until"_L1, 60}});
        r.reply(r.asked(u"history"_s), Rig::page({message(u"6"_s, 60), message(u"5b"_s, 55), message(u"5"_s, 50)}, true));
        QCOMPARE(Rig::ids(v), (QStringList{u"5"_s, u"5b"_s, u"6"_s}));
    }

    // a message that comes while the page is on its way, read before it was
    // there: it stays when the page comes
    void liveWhileAsked()
    {
        Rig r;
        r.up();
        View *v = r.messages();
        const Asked a = r.asked(u"history"_s);
        r.update(u"event"_s, {{"event"_L1, message(u"9"_s, 90)}});
        r.reply(a, Rig::page({message(u"8"_s, 80), message(u"7"_s, 70)}, true));
        QCOMPARE(Rig::ids(v), (QStringList{u"7"_s, u"8"_s, u"9"_s}));
    }
    // and what was changed or deleted meanwhile does not come back as it was
    void changedWhileAsked()
    {
        Rig r;
        r.up();
        View *v = open(r, {message(u"8"_s, 80), message(u"7"_s, 70)});
        r.update(u"history"_s, {{"room"_L1, u"r1"_s}});
        const Asked a = r.asked(u"history"_s);
        r.update(u"event"_s, {{"event"_L1, message(u"8"_s, 80, u"edited"_s)}});
        r.update(u"event_removed"_s, {{"room"_L1, u"r1"_s}, {"event"_L1, u"7"_s}});
        r.reply(a, Rig::page({message(u"8"_s, 80, u"old"_s), message(u"7"_s, 70)}, true));
        QCOMPARE(Rig::ids(v), QStringList{u"8"_s});
        QCOMPARE(v->get(0).value(u"text"_s).toString(), u"edited"_s);
    }

    // a page that did not come is no end of the history
    void failedPageCanBeAskedAgain()
    {
        Rig r;
        r.up();
        View *v = open(r, {message(u"2"_s, 20)});
        v->extendOlder(3);
        r.fail(r.asked(u"history"_s), u"timeout"_s);
        QVERIFY(!v->extending());
        QVERIFY(!v->exhausted());
        v->extendOlder(3);
        r.reply(r.asked(u"history"_s), Rig::page({message(u"1"_s, 10)}, false));
        QCOMPARE(Rig::ids(v), (QStringList{u"1"_s, u"2"_s}));
    }

    // something old changes (a reaction on a message of last year) that the
    // window does not reach: no row above a gap. It comes with its page
    void oldOneChanges()
    {
        Rig r;
        r.up();
        View *v = open(r, {message(u"9"_s, 90), message(u"8"_s, 80)});
        r.update(u"event"_s, {{"event"_L1, message(u"1"_s, 10, u"reacted to"_s)}});
        QCOMPARE(Rig::ids(v), (QStringList{u"8"_s, u"9"_s}));
        v->extendOlder(3);
        const Asked a = r.asked(u"history"_s);
        QCOMPARE(a.params["before"_L1].toString(), u"8"_s);
        r.reply(a, Rig::page({message(u"2"_s, 20), message(u"1"_s, 10, u"reacted to"_s)}, false));
        QCOMPARE(Rig::ids(v), (QStringList{u"1"_s, u"2"_s, u"8"_s, u"9"_s}));
        // the whole chat is there now: a late one is in its place
        r.update(u"event"_s, {{"event"_L1, message(u"0"_s, 5)}});
        QCOMPARE(Rig::ids(v).first(), u"0"_s);
    }

    // the oldest one shown is deleted for me: older ones are asked for by the
    // one that is the oldest now
    void oldestIsDeleted()
    {
        Rig r;
        r.up();
        View *v = open(r, {message(u"3"_s, 30), message(u"2"_s, 20), message(u"1"_s, 10)});
        r.update(u"event_removed"_s, {{"room"_L1, u"r1"_s}, {"event"_L1, u"1"_s}});
        v->extendOlder(3);
        QCOMPARE(r.asked(u"history"_s).params["before"_L1].toString(), u"2"_s);
    }

    // a chat never opened: nothing of it is asked or kept
    void otherChats()
    {
        Rig r;
        r.up();
        View *v = open(r, {message(u"1"_s, 10)});
        r.update(u"event"_s, {{"event"_L1, message(u"x"_s, 99, u"to another"_s, 0, u"r2"_s)}});
        QCOMPARE(Rig::ids(v), QStringList{u"1"_s});
    }
    // a quote shows a picture of what it answers; deleted or edited meanwhile,
    // what answers it is asked for again, and once
    void quotes()
    {
        Rig r;
        r.up();
        View *v = r.messages(u"r1"_s, 10);
        QJsonObject photo = message(u"photo"_s, 1000), answer = message(u"answer"_s, 2000), film = message(u"film"_s, 3000), link = message(u"link"_s, 4000);
        answer["reply_to"_L1] = QJsonObject{{"id"_L1, u"photo"_s}, {"preview"_L1, u"m.image:x"_s}, {"thumb_path"_L1, u"/m/a.jpg"_s}};
        film["reply_to"_L1] = QJsonObject{{"id"_L1, u"older"_s}, {"preview"_L1, u"m.video:x"_s}, {"video_path"_L1, u"/m/a.mp4"_s}, {"video"_L1, true}};
        link["reply_to"_L1] = QJsonObject{{"id"_L1, u"older2"_s}, {"preview"_L1, u"look"_s}, {"text"_L1, u"look\nhttps://example.com/a."_s}, {"link_title"_L1, u"T"_s}};
        r.reply(r.asked(u"history"_s), Rig::page({link, film, answer, photo}, false));
        QTRY_COMPARE(v->count(), 4);
        const auto quote = [&](const QString &id) {
            for (int i = 0; i < v->count(); ++i)
                if (v->data(v->index(i), View::IdRole).toString().endsWith(u'/' + id))
                    return v->data(v->index(i), View::ItemRole).toMap().value(u"reply_to"_s).toMap();
            return QVariantMap();
        };
        QCOMPARE(quote(u"answer"_s).value(u"thumbnail_path"_s).toString(), u"/m/a.jpg"_s);
        QCOMPARE(quote(u"film"_s).value(u"video_path"_s).toString(), u"/m/a.mp4"_s);
        QVERIFY(quote(u"film"_s).value(u"video"_s).toBool());
        QCOMPARE(quote(u"link"_s).value(u"link"_s).toString(), u"https://example.com/a"_s);
        QCOMPARE(quote(u"link"_s).value(u"link_title"_s).toString(), u"T"_s);

        // a reaction changes nothing of it
        photo["reactions"_L1] = QJsonArray{QJsonObject{{"key"_L1, u"x"_s}, {"count"_L1, 1}}};
        r.update(u"event"_s, {{"event"_L1, photo}});
        QVERIFY(r.nothingAsked(u"event"_s));
        photo["redacted"_L1] = true;
        r.update(u"event"_s, {{"event"_L1, photo}});
        const Asked a = r.asked(u"event"_s);
        QCOMPARE(a.params["event"_L1].toString(), u"answer"_s);
        answer["reply_to"_L1] = QJsonObject{{"id"_L1, u"photo"_s}, {"preview"_L1, u"\U0001F6AB"_s}};
        r.reply(a, {{"event"_L1, answer}});
        QTRY_VERIFY(quote(u"answer"_s).value(u"thumbnail_path"_s).toString().isEmpty());
        QVERIFY(r.nothingAsked(u"event"_s));
    }
};

QTEST_MAIN(TestMessageHistory)
#include "tst_messagehistory.moc"
