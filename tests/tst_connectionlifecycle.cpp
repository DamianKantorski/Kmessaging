// The bridge comes late, answers late, twice or never; the account logs out,
// another logs in; chats are changed faster than they load; the app closes in
// the middle of it all (src/bridge/bridge.cpp, src/view.cpp).
//
// (The networks' own connections are the Go side's: bridged/internal/api.)
#include "rig.h"

class TestConnectionLifecycle : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // its data still in use by an app that is closing: tried again until it starts
    void startsLater()
    {
        Rig r(u"whatsapp"_s, KMB_IN_USE);
        QTRY_COMPARE(r.at<int()>("fake_started")(), 1);
        QVERIFY(!r.client->daemonUp());
        QVERIFY(!r.client->bridgeError().isEmpty());
        r.at<void(int64_t)>("fake_reset")(1);
        QTRY_COMPARE_WITH_TIMEOUT(r.at<int()>("fake_started")(), 1, 4000);
        QVERIFY(r.client->bridgeError().isEmpty());
        r.up();
        QVERIFY(r.client->isConnected());
    }

    void ofAnotherVersion()
    {
        Rig r;
        QTRY_COMPARE(r.at<int()>("fake_started")(), 1);
        r.say({{"update"_L1, u"ready"_s}, {"api"_L1, 1}});
        QVERIFY(!r.client->daemonUp());
        QVERIFY(!r.client->bridgeError().isEmpty());
        QVERIFY(r.nothingAsked(u"hello"_s));
    }

    // asked before the bridge is there: answered at once, with an error
    void askedTooEarly()
    {
        Rig r;
        QVariantMap error;
        r.client->call(u"send_text"_s, {{u"chat_id"_s, r.key(u"r1"_s)}, {u"text"_s, u"hi"_s}}, [&](const QVariantMap &, const QVariantMap &e) { error = e; });
        QCOMPARE(error.value(u"code"_s).toString(), u"ERROR_CODE_UNAVAILABLE"_s);
    }

    void nonsenseIsIgnored()
    {
        Rig r;
        r.up();
        for (const QByteArray &raw : {QByteArray(), QByteArray("{"), QByteArray("[1,2]"), QByteArray("null"), QByteArray("{\"id\":\"x\"}"), QByteArray("{\"id\":99999,\"result\":{}}"),
                                      QByteArray("{\"update\":7}"), QByteArray("{\"update\":\"event\",\"network\":\"whatsapp\",\"event\":[]}"), QByteArray("\xff\xfe\x00", 3)})
            r.sayRaw(raw);
        View *v = r.view(u"chats"_s);
        QTRY_COMPARE(v->count(), 2);
    }

    // a chat, another, and back before any has loaded: each answer is for the
    // view it was asked for, in whatever order they come
    void chatsChangedQuickly()
    {
        Rig r;
        r.up();
        View *v = r.messages(u"r1"_s);
        const Asked first = r.asked(u"history"_s);
        v->setParams({{u"chat_id"_s, r.key(u"r2"_s)}});
        const Asked second = r.asked(u"history"_s);
        v->setParams({{u"chat_id"_s, r.key(u"r1"_s)}});
        const Asked third = r.asked(u"history"_s);
        QCOMPARE(second.params["room"_L1].toString(), u"r2"_s);
        QCOMPARE(third.params["room"_L1].toString(), u"r1"_s);

        r.reply(second, Rig::page({message(u"b"_s, 1, u"of r2"_s, 0, u"r2"_s)}, false));
        QCOMPARE(v->count(), 0);
        QVERIFY(!v->ready());
        r.reply(third, Rig::page({message(u"a2"_s, 2)}, false));
        QCOMPARE(Rig::ids(v), QStringList{u"a2"_s});
        r.reply(first, Rig::page({message(u"a1"_s, 1)}, false)); // the oldest answer last
        QCOMPARE(Rig::ids(v), QStringList{u"a2"_s});
        // a live one for the chat left behind
        r.update(u"event"_s, {{"event"_L1, message(u"b2"_s, 3, u"x"_s, 0, u"r2"_s)}});
        QCOMPARE(Rig::ids(v), QStringList{u"a2"_s});
    }

    // many times over, with answers in the wrong order
    void chatsChangedManyTimes()
    {
        Rig r;
        r.up();
        View *v = r.messages(u"r1"_s);
        QList<Asked> all{r.asked(u"history"_s)};
        for (int i = 0; i < 40; ++i) {
            v->setParams({{u"chat_id"_s, r.key(i % 2 ? u"r1"_s : u"r2"_s)}});
            all << r.asked(u"history"_s);
        }
        const Asked last = all.takeLast();
        std::reverse(all.begin(), all.end());
        for (const Asked &a : std::as_const(all))
            r.reply(a, Rig::page({message(u"old"_s, 1, u"x"_s, 0, a.params["room"_L1].toString())}, false));
        QCOMPARE(v->count(), 0);
        r.reply(last, Rig::page({message(u"new"_s, 1)}, false));
        QCOMPARE(Rig::ids(v), QStringList{u"new"_s});
    }

    // the chat is closed while it loads, and while older ones do
    void closedMeanwhile()
    {
        Rig r;
        r.up();
        r.messages();
        const Asked a = r.asked(u"history"_s);
        r.views.clear();
        r.reply(a, Rig::page({message(u"1"_s, 1)}, true));

        View *v = r.messages();
        r.reply(r.asked(u"history"_s), Rig::page({message(u"1"_s, 1)}, true));
        v->extendOlder(3);
        const Asked b = r.asked(u"history"_s);
        r.views.clear();
        r.reply(b, Rig::page({message(u"0"_s, 0)}, false));
        r.update(u"event"_s, {{"event"_L1, message(u"2"_s, 2)}});
    }

    // no answer: given up on, once; one that comes after that, or twice, is
    // not heard again
    void noAnswer()
    {
        Rig r;
        r.up();
        BridgedConnection::instance()->setPatience(40);
        int answers = 0;
        QVariantMap error;
        r.client->call(u"send_text"_s, {{u"chat_id"_s, r.key(u"r1"_s)}, {u"text"_s, u"hi"_s}}, [&](const QVariantMap &, const QVariantMap &e) {
            ++answers;
            error = e;
        });
        const Asked a = r.asked(u"send"_s);
        QTRY_COMPARE(answers, 1);
        QCOMPARE(error.value(u"code"_s).toString(), u"ERROR_CODE_TIMEOUT"_s);
        r.reply(a, {{"event"_L1, u"e"_s}});
        r.reply(a, {{"event"_L1, u"e"_s}});
        QCOMPARE(answers, 1);

        r.client->call(u"send_text"_s, {{u"chat_id"_s, r.key(u"r1"_s)}, {u"text"_s, u"hi"_s}}, [&](const QVariantMap &, const QVariantMap &) { ++answers; });
        const Asked b = r.asked(u"send"_s);
        r.reply(b, {{"event"_L1, u"e"_s}});
        r.reply(b, {{"event"_L1, u"e"_s}});
        QTest::qWait(80);
        QCOMPARE(answers, 2);
    }

    // the app closes with requests out: nobody is called back, and nothing
    // comes after the bridge has stopped
    void quitInTheMiddle()
    {
        bool called = false;
        auto r = std::make_unique<Rig>();
        r->up();
        r->messages();
        const Asked a = r->asked(u"history"_s);
        r->client->call(u"send_text"_s, {{u"chat_id"_s, r->key(u"r1"_s)}, {u"text"_s, u"hi"_s}}, [&](const QVariantMap &, const QVariantMap &) { called = true; });
        // said, but not handled yet: still in the event queue as it closes
        const QByteArray raw = QJsonDocument(QJsonObject{{"id"_L1, a.id}, {"result"_L1, QJsonObject()}}).toJson();
        r->at<bool(const char *, int32_t)>("fake_say")(raw.constData(), int32_t(raw.size()));
        r->views.clear();
        r->bridges.reset();
        QCOMPARE(r->at<int()>("fake_stopped")(), 1);
        QVERIFY(!r->sayRaw(raw));
        QCoreApplication::processEvents();
        QVERIFY(!called);
        // (the other way round: the networks go first, the chats' views after)
        auto q = std::make_unique<Rig>();
        q->up();
        q->messages();
        (void)q->asked(u"history"_s);
        q->bridges.reset();
        q->views.clear();
    }

    // the list could not be had: it is asked for again, not given up on
    void chatListFails()
    {
        Rig r;
        QTRY_COMPARE(r.at<int()>("fake_started")(), 1);
        View *v = r.view(u"chats"_s);
        r.say({{"update"_L1, u"ready"_s}, {"api"_L1, 1000}});
        r.reply(r.asked(u"hello"_s), r.helloWith({u"me"_s}));
        r.fail(r.asked(u"chats"_s), u"timeout"_s);
        Asked again;
        for (int i = 0; i < 80 && !again.id; ++i)
            again = r.asked(u"chats"_s);
        QVERIFY(again.id);
        r.reply(again, {{"chats"_L1, QJsonArray{room(u"r1"_s, u"Anna"_s)}}});
        QTRY_COMPARE(v->count(), 1);
    }

    // logged out by the network and in again, over and over: the chats stay,
    // and nothing piles up
    void reconnects()
    {
        Rig r;
        r.up();
        View *chats = r.view(u"chats"_s);
        View *v = r.messages();
        r.reply(r.asked(u"history"_s), Rig::page({message(u"1"_s, 1)}, false));
        QTRY_COMPARE(chats->count(), 2);
        QSignalSpy connected(r.client, &Service::serviceConnectedChanged);
        for (int i = 0; i < 30; ++i) {
            const bool out = i % 2 == 0;
            r.update(u"state"_s);
            r.reply(r.asked(u"hello"_s), r.helloWith({u"me"_s}, out ? u"BAD_CREDENTIALS"_s : u"CONNECTED"_s));
            QCOMPARE(r.client->loggedOut(), out);
            QVERIFY(r.client->isConnected()); // (the chats can be read either way)
        }
        QCOMPARE(connected.size(), 0);
        QCOMPARE(chats->count(), 2);
        QCOMPARE(Rig::ids(v), QStringList{u"1"_s});
        // (the same chats asked for once more at most, not 30 times)
        r.asked(u"chats"_s);
        QVERIFY(r.nothingAsked(u"chats"_s));
        QVERIFY(r.nothingAsked(u"history"_s));
        // what came while it was away is read when the bridge says so
        r.update(u"history"_s, {{"room"_L1, u"r1"_s}});
        r.reply(r.asked(u"history"_s), Rig::page({message(u"2"_s, 2), message(u"1"_s, 1)}, false));
        QCOMPARE(Rig::ids(v), (QStringList{u"1"_s, u"2"_s}));
    }

    // out, and in with another account: nothing of the first one is shown, not
    // from an answer that was still on its way either
    void anotherAccount()
    {
        Rig r;
        r.up({room(u"r1"_s, u"Anna"_s, 1, 4)});
        View *chats = r.view(u"chats"_s);
        QTRY_COMPARE(chats->count(), 1);
        QCOMPARE(r.client->unread(), 4);
        View *v = r.messages();
        const Asked history = r.asked(u"history"_s);

        r.update(u"logins"_s);
        r.reply(r.asked(u"hello"_s), r.helloWith({}));
        QVERIFY(!r.client->isConnected());
        QVERIFY(r.client->needsLogin());
        QCOMPARE(r.client->unread(), 0);
        r.reply(history, Rig::page({message(u"secret"_s, 1)}, false));
        QCOMPARE(v->count(), 0);

        r.update(u"logins"_s);
        r.reply(r.asked(u"hello"_s), r.helloWith({u"other"_s}));
        QVERIFY(r.client->isConnected());
        QCoreApplication::processEvents();
        QVERIFY2(chats->count() == 0, "the first account's chats under the second");
        r.reply(r.asked(u"chats"_s), {{"chats"_L1, QJsonArray{room(u"n1"_s, u"New"_s), room(u"n2"_s, u"Newer"_s)}}});
        QTRY_COMPARE(chats->count(), 2);
        QCOMPARE(chats->byId(r.key(u"r1"_s)), QVariantMap());
    }
    // one account in place of another, told in one go
    void accountReplaced()
    {
        Rig r;
        r.up();
        View *chats = r.view(u"chats"_s);
        QTRY_COMPARE(chats->count(), 2);
        r.update(u"logins"_s);
        r.reply(r.asked(u"hello"_s), r.helloWith({u"other"_s}));
        QCOMPARE(chats->count(), 0);
        r.reply(r.asked(u"chats"_s), {{"chats"_L1, QJsonArray{room(u"n1"_s, u"New"_s)}}});
        QTRY_COMPARE(chats->count(), 1);
        // a second one beside it takes nothing away
        r.update(u"logins"_s);
        r.reply(r.asked(u"hello"_s), r.helloWith({u"other"_s, u"second"_s}));
        QCOMPARE(chats->count(), 1);
    }

    // what a view had before the login went is let go of: another chat in the
    // same view does not get the first one's messages
    void oldSubscriptionsEnd()
    {
        Rig r;
        r.up();
        View *v = r.messages(u"r1"_s);
        r.reply(r.asked(u"history"_s), Rig::page({message(u"1"_s, 1)}, false));
        for (const QStringList &who : {QStringList(), QStringList{u"me"_s}}) {
            r.update(u"logins"_s);
            r.reply(r.asked(u"hello"_s), r.helloWith(who));
        }
        r.reply(r.asked(u"chats"_s), {{"chats"_L1, QJsonArray{room(u"r1"_s, u"Anna"_s), room(u"r2"_s, u"Marco"_s)}}});
        r.reply(r.asked(u"history"_s), Rig::page({message(u"1"_s, 1)}, false));
        QVERIFY(r.client->memoryCounts().endsWith(u"in 1 views"_s));
        v->setParams({{u"chat_id"_s, r.key(u"r2"_s)}});
        r.reply(r.asked(u"history"_s), Rig::page({}, false));
        r.update(u"event"_s, {{"event"_L1, message(u"2"_s, 2)}});
        QCOMPARE(v->count(), 0);
    }

    void listOfTheAccountBefore()
    {
        Rig r;
        QTRY_COMPARE(r.at<int()>("fake_started")(), 1);
        View *chats = r.view(u"chats"_s);
        r.say({{"update"_L1, u"ready"_s}, {"api"_L1, 1000}});
        r.reply(r.asked(u"hello"_s), r.helloWith({u"me"_s}));
        const Asked old = r.asked(u"chats"_s); // not answered yet
        for (const QStringList &who : {QStringList(), QStringList{u"other"_s}}) {
            r.update(u"logins"_s);
            r.reply(r.asked(u"hello"_s), r.helloWith(who));
        }
        r.reply(old, {{"chats"_L1, QJsonArray{room(u"r1"_s, u"Anna"_s)}}});
        QTest::qWait(10);
        QCOMPARE(chats->count(), 0);
        r.reply(r.asked(u"chats"_s), {{"chats"_L1, QJsonArray{room(u"n1"_s, u"New"_s)}}});
        QTRY_COMPARE(chats->count(), 1);
        QCOMPARE(chats->get(0).value(u"name"_s).toString(), u"New"_s);
    }
};

QTEST_MAIN(TestConnectionLifecycle)
#include "tst_connectionlifecycle.moc"
