// What every network through the bridge has to do the same, asked of each; and
// what only some can do, which the others must say they can't. (What their
// connectors promise is checked on the Go side: bridged/internal/core.)
#include "rig.h"

#include <QLoggingCategory>

static QStringList s_log;

class TestNetworkContract : public QObject
{
    Q_OBJECT

    static void networks()
    {
        QTest::addColumn<QString>("network");
        for (const char *n : {"whatsapp", "messenger", "instagram", "signal"})
            QTest::newRow(n) << QString::fromLatin1(n);
    }
    // the answer to a call, with how often it came
    struct Answer {
        int times = 0;
        QVariantMap result, error;
    };
    static std::shared_ptr<Answer> call(Rig &r, const QString &method, const QVariantMap &params)
    {
        auto a = std::make_shared<Answer>();
        r.client->call(method, params, [a](const QVariantMap &result, const QVariantMap &error) {
            ++a->times;
            a->result = result;
            a->error = error;
        });
        return a;
    }

private Q_SLOTS:
    void ids_data() { networks(); }
    void ids()
    {
        QFETCH(QString, network);
        Rig r(network);
        const QString chat = r.client->chatKey(u"!room:x"_s), msg = r.client->messageKey(u"!room:x"_s, u"$event/with"_s);
        QCOMPARE(Service::nameForId(chat), network);
        QCOMPARE(Service::nameForId(msg), network);
        QCOMPARE(r.client->roomOf(chat), u"!room:x"_s);
        QCOMPARE(r.client->roomOf(msg), u"!room:x"_s);
        QCOMPARE(r.client->eventOf(msg), u"$event/with"_s);
        QCOMPARE(r.client->eventOf(chat), QString());
        // another network's is not taken for its own
        for (BridgeClient *other : r.bridges->clients())
            if (other != r.client) {
                QCOMPARE(other->roomOf(chat), QString());
                QVERIFY(Service::nameForId(other->chatKey(u"x"_s)) != network);
            }
        QCOMPARE(Service::nameForId(u"nothing"_s), QString());
    }

    // one request each, of this network and chat; its error comes back as one,
    // and the answer once
    void methods_data()
    {
        QTest::addColumn<QString>("network");
        QTest::addColumn<QString>("method");
        QTest::addColumn<QVariantMap>("params");
        QTest::addColumn<QString>("asked");
        const QHash<QString, QString> prefix{{u"whatsapp"_s, u"wa"_s}, {u"messenger"_s, u"fb"_s}, {u"instagram"_s, u"ig"_s}, {u"signal"_s, u"sig"_s}};
        for (auto p = prefix.cbegin(); p != prefix.cend(); ++p) {
            const QString chat = *p + u":r1"_s, msg = chat + u"/e1"_s;
            const auto row = [&](const char *method, QVariantMap params, const char *asked, bool ofMessage = false) {
                params.insert(ofMessage ? u"message_id"_s : u"chat_id"_s, ofMessage ? msg : chat);
                QTest::addRow("%s %s", qPrintable(p.key()), method) << p.key() << QString::fromLatin1(method) << params << QString::fromLatin1(asked);
            };
            row("send_text", {{u"text"_s, u"hi"_s}}, "send");
            row("send_media", {{u"path"_s, u"/x/a.png"_s}}, "send_media");
            row("send_album", {{u"files"_s, QVariantList{QVariantMap{{u"path"_s, u"/x/a.png"_s}}}}}, "send_album");
            row("chat_mark_read", {{u"up_to_message_id"_s, msg}}, "read");
            row("chat_typing", {{u"composing"_s, true}}, "typing");
            row("chat_pin", {{u"pinned"_s, true}}, "tag");
            row("chat_archive", {{u"archived"_s, true}}, "tag");
            row("chat_mute", {{u"muted"_s, true}}, "mute");
            row("chat_mark_unread", {}, "mark_unread");
            row("chat_block", {{u"blocked"_s, true}}, "block");
            row("chat_takes", {}, "takes");
            row("search_messages", {{u"query"_s, u"x"_s}, {u"limit"_s, 5}}, "search");
            row("message_react", {{u"emoji"_s, u"👍"_s}}, "react", true);
            row("message_edit", {{u"text"_s, u"better"_s}}, "edit", true);
            row("message_revoke", {}, "redact", true);
            row("message_forward", {{u"chat_ids"_s, QStringList{chat, u"tg:5"_s}}}, "forward", true);
            row("send_cancel", {}, "cancel", true);
            row("send_retry", {}, "retry", true);
        }
    }
    void methods()
    {
        QFETCH(QString, network);
        QFETCH(QString, method);
        QFETCH(QVariantMap, params);
        QFETCH(QString, asked);
        Rig r(network);
        r.up();
        auto good = call(r, method, params);
        const Asked a = r.asked(asked);
        QVERIFY2(a.id, "nothing was asked");
        QCOMPARE(a.params["network"_L1].toString(), network);
        QCOMPARE(a.params["room"_L1].toString(), u"r1"_s);
        if (params.contains(u"message_id"_s) && asked != "retry"_L1)
            QCOMPARE(a.params["event"_L1].toString(), u"e1"_s);
        QCOMPARE(good->times, 0);
        r.reply(a, {{"event"_L1, u"new"_s}});
        r.reply(a, {{"event"_L1, u"new"_s}});
        QCOMPARE(good->times, 1);
        QVERIFY(good->error.isEmpty());
        if (method == "send_text"_L1 || method == "send_media"_L1)
            QCOMPARE(good->result.value(u"message_id"_s).toString(), r.client->messageKey(u"r1"_s, u"new"_s));
        if (method == "message_forward"_L1)
            QCOMPARE(a.params["rooms"_L1].toArray(), QJsonArray{u"r1"_s}); // not to another network

        auto bad = call(r, method, params);
        r.fail(r.asked(asked), u"rejected"_s);
        QCOMPARE(bad->times, 1);
        QCOMPARE(bad->error.value(u"code"_s).toString(), u"ERROR_CODE_REJECTED"_s);
        QVERIFY(bad->result.isEmpty());
    }

    // what only some have: done where can() says so, refused where it does not
    void optional_data() { networks(); }
    void optional()
    {
        QFETCH(QString, network);
        Rig r(network);
        r.up();
        const QVariantMap msg{{u"message_id"_s, r.client->messageKey(u"r1"_s, u"e1"_s)}};
        for (const auto &[feature, method, asked] : {std::tuple(u"star"_s, u"message_star"_s, u"star"_s), std::tuple(u"delete_for_me"_s, u"message_delete"_s, u"delete_for_me"_s)}) {
            auto a = call(r, method, msg);
            if (r.client->can(feature)) {
                r.reply(r.asked(asked), {});
                QVERIFY(a->error.isEmpty());
            } else {
                QCOMPARE(a->error.value(u"code"_s).toString(), u"ERROR_CODE_UNIMPLEMENTED"_s);
                QVERIFY(r.nothingAsked(asked));
            }
            QCOMPARE(a->times, 1);
        }
        QVERIFY(!r.client->can(u"flying"_s));
        QCOMPARE(call(r, u"fly"_s, {{u"chat_id"_s, r.key(u"r1"_s)}})->error.value(u"code"_s).toString(), u"ERROR_CODE_UNIMPLEMENTED"_s);
    }

    // a message's way: waiting, there, read; a second receipt changes nothing,
    // and a failed one says why and can't be edited as if it had been sent
    void states_data() { networks(); }
    void states()
    {
        QFETCH(QString, network);
        Rig r(network);
        r.up();
        View *v = r.messages();
        r.reply(r.asked(u"history"_s), Rig::page({}, false));
        const QString id = r.client->messageKey(u"r1"_s, u"m"_s);
        const auto status = [&] { return v->byId(id).value(u"status"_s).toString(); };

        r.update(u"event"_s, {{"event"_L1, mine(u"m"_s, 10, u"sending"_s)}});
        QCOMPARE(status(), u"MESSAGE_STATUS_PENDING"_s);
        QVERIFY(v->byId(id).value(u"edit_until_ms"_s).toLongLong() == 0);
        QJsonObject failed = mine(u"m"_s, 10, u"failed"_s);
        failed["error"_L1] = u"no network"_s;
        r.update(u"event"_s, {{"event"_L1, failed}});
        QCOMPARE(status(), u"MESSAGE_STATUS_FAILED"_s);
        QCOMPARE(v->byId(id).value(u"error"_s).toString(), u"no network"_s);

        // sent again: newer now, and one row still
        r.update(u"event"_s, {{"event"_L1, message(u"other"_s, 15)}});
        r.update(u"event"_s, {{"event"_L1, mine(u"m"_s, 20, u"sending"_s)}});
        QCOMPARE(Rig::ids(v), (QStringList{u"other"_s, u"m"_s}));
        r.update(u"event"_s, {{"event"_L1, mine(u"m"_s, 20, u"sent"_s)}});
        QCOMPARE(status(), u"MESSAGE_STATUS_SENT"_s);
        QCOMPARE(v->byId(id).value(u"error"_s).toString(), QString());

        // read: asked for the row once, though told twice
        QJsonObject read = mine(u"m"_s, 20, u"sent"_s);
        read["read"_L1] = true;
        r.update(u"receipt"_s, {{"room"_L1, u"r1"_s}});
        r.reply(r.asked(u"event"_s), {{"event"_L1, read}});
        QCOMPARE(status(), u"MESSAGE_STATUS_READ"_s);
        r.update(u"receipt"_s, {{"room"_L1, u"r1"_s}});
        QVERIFY(r.nothingAsked(u"event"_s));
        QCOMPARE(status(), u"MESSAGE_STATUS_READ"_s);
        QCOMPARE(v->count(), 2);

        // taken back from the queue: out of the chat, and what the network
        // says of it afterwards does not bring a ghost's receipt
        r.update(u"event_removed"_s, {{"room"_L1, u"r1"_s}, {"event"_L1, u"m"_s}});
        QCOMPARE(Rig::ids(v), QStringList{u"other"_s});
    }

    // what was pasted to log in stays out of the log, whatever is wrong with it
    // or with the answer
    void secretsStayOutOfTheLog_data() { networks(); }
    void secretsStayOutOfTheLog()
    {
        QFETCH(QString, network);
        s_log.clear();
        QLoggingCategory::setFilterRules(u"kmessaging.*=true"_s);
        const auto before = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &t) { s_log << t; });
        {
            Rig r(network);
            r.up();
            r.client->startLogin(u"cookies"_s);
            r.reply(r.asked(u"login_start"_s), {{"process"_L1, u"p1"_s}, {"step"_L1, QJsonObject{{"type"_L1, u"user_input"_s}}}});
            r.client->submitLogin({{u"password"_s, u"S3CRET"_s}, {u"token"_s, u"S3CRET"_s}});
            const Asked a = r.asked(u"login_submit"_s);
            r.sayRaw("{\"id\":" + QByteArray::number(a.id) + ",\"result\":{\"cookies\":\"S3CRET\"");
            r.reply(a, {{"process"_L1, u"p1"_s}, {"step"_L1, QJsonObject{{"type"_L1, u"strange"_s}, {"secret"_L1, u"S3CRET"_s}}}});
            r.client->submitLogin({{u"password"_s, u"S3CRET"_s}});
            r.fail(r.asked(u"login_submit"_s));
        }
        qInstallMessageHandler(before);
        QLoggingCategory::setFilterRules({});
        QVERIFY2(!s_log.join(u'\n').contains("S3CRET"_L1), qPrintable(s_log.join(u'\n')));
    }

    // another network's news are not this one's
    void apart_data() { networks(); }
    void apart()
    {
        QFETCH(QString, network);
        Rig r(network);
        r.up();
        View *v = r.messages();
        r.reply(r.asked(u"history"_s), Rig::page({}, false));
        r.say({{"update"_L1, u"event"_s}, {"network"_L1, u"elsewhere"_s}, {"event"_L1, message(u"x"_s, 1)}});
        r.say({{"update"_L1, u"room_deleted"_s}, {"network"_L1, u"elsewhere"_s}, {"room"_L1, u"r1"_s}});
        QCOMPARE(v->count(), 0);
        View *chats = r.view(u"chats"_s);
        QTRY_COMPARE(chats->count(), 2);
    }
};

QTEST_MAIN(TestNetworkContract)
#include "tst_networkcontract.moc"
