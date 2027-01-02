// What a message becomes on its way from the bridge to the screen: each kind,
// whole and with parts missing, and Protobuf to QML's values and back.
#include "rig.h"

#include "pbconvert.h"

#include "whatevr/v2/messages.pb.h"

class TestMessageKinds : public QObject
{
    Q_OBJECT

    std::unique_ptr<Rig> m_rig;
    View *m_view = nullptr;
    int m_n = 0;

    QVariantMap shown(const QJsonObject &content, const QJsonObject &more = {})
    {
        ++m_n;
        QJsonObject m = message(u"k%1"_s.arg(m_n), 1000 + m_n);
        m["content"_L1] = content;
        for (auto it = more.begin(); it != more.end(); ++it)
            m.insert(it.key(), it.value());
        m_rig->update(u"event"_s, {{"room"_L1, u"r1"_s}, {"event"_L1, m}});
        const int last = m_view->count() - 1;
        for (int i = last; i >= 0; --i)
            if (m_view->data(m_view->index(i), View::IdRole).toString().endsWith(m["id"_L1].toString()))
                return m_view->data(m_view->index(i), View::ItemRole).toMap();
        return {};
    }

private Q_SLOTS:
    void init()
    {
        m_rig = std::make_unique<Rig>(u"signal"_s);
        m_rig->up();
        m_view = m_rig->messages(u"r1"_s, 200);
        m_rig->reply(m_rig->asked(u"history"_s), Rig::page({}, false));
    }
    void cleanup() { m_rig.reset(); }

    void kinds_data()
    {
        QTest::addColumn<QJsonObject>("content");
        QTest::addColumn<QJsonObject>("more");
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("text");
        const QJsonObject info{{"mimetype"_L1, u"image/jpeg"_s}, {"w"_L1, 800}, {"h"_L1, 600}, {"size"_L1, 1234}};
        const auto row = [](const char *name, const QJsonObject &c, const QString &kind, const QString &text, const QJsonObject &more = {}) {
            QTest::newRow(name) << c << more << kind << text;
        };
        row("text", {{"msgtype"_L1, u"m.text"_s}, {"body"_L1, u"hi"_s}}, u"text_body"_s, u"hi"_s);
        row("empty", {}, u"text_body"_s, {});
        row("notice", {{"msgtype"_L1, u"m.notice"_s}, {"body"_L1, u"n"_s}}, u"text_body"_s, u"n"_s);
        row("emote", {{"msgtype"_L1, u"m.emote"_s}, {"body"_L1, u"waves"_s}}, u"text_body"_s, u"* Anna waves"_s);
        row("unknown", {{"msgtype"_L1, u"m.new.kind"_s}, {"body"_L1, u"what it says"_s}}, u"text_body"_s, u"what it says"_s);
        row("photo", {{"msgtype"_L1, u"m.image"_s}, {"body"_L1, u"a.jpg"_s}, {"info"_L1, info}}, u"image"_s, {});
        row("photo, caption", {{"msgtype"_L1, u"m.image"_s}, {"body"_L1, u"us"_s}, {"filename"_L1, u"a.jpg"_s}}, u"image"_s, u"us"_s);
        row("gif", {{"msgtype"_L1, u"m.image"_s}, {"body"_L1, u"a.gif"_s}, {"info"_L1, QJsonObject{{"mimetype"_L1, u"image/gif"_s}}}}, u"gif"_s, {});
        row("film", {{"msgtype"_L1, u"m.video"_s}, {"body"_L1, u"a.mp4"_s}}, u"video"_s, {});
        row("sound", {{"msgtype"_L1, u"m.audio"_s}, {"body"_L1, u"song.mp3"_s}}, u"audio"_s, {});
        row("voice", {{"msgtype"_L1, u"m.audio"_s}, {"body"_L1, u"v.ogg"_s}, {"org.matrix.msc3245.voice"_L1, QJsonObject()}}, u"voice"_s, {});
        row("voice, unmarked", {{"msgtype"_L1, u"m.audio"_s}, {"body"_L1, u"audio.aac"_s}}, u"voice"_s, {});
        row("file", {{"msgtype"_L1, u"m.file"_s}, {"body"_L1, u"a.pdf"_s}}, u"document"_s, {});
        row("place", {{"msgtype"_L1, u"m.location"_s}, {"body"_L1, u"here"_s}}, u"text_body"_s, u"here"_s);
        row("sticker", {{"body"_L1, u"x"_s}}, u"sticker"_s, {}, {{"type"_L1, u"m.sticker"_s}});
        row("unsupported", {{"msgtype"_L1, u"m.notice"_s}, {"body"_L1, u"English"_s}}, u"unsupported"_s, {}, {{"unsupported"_L1, u"xma"_s}});
        row("gone", {{"msgtype"_L1, u"m.notice"_s}, {"body"_L1, u"Attachment no longer available"_s}}, u"unsupported"_s, {}, {{"unsupported"_L1, u"gone"_s}});
        // what should be an object, a number or a string and is not
        row("wrong types", {{"msgtype"_L1, 5}, {"body"_L1, QJsonArray{1}}, {"info"_L1, u"x"_s}}, u"text_body"_s, {});
        row("photo of nothing", {{"msgtype"_L1, u"m.image"_s}, {"info"_L1, QJsonArray()}}, u"image"_s, {});
        row("photo of a negative size", {{"msgtype"_L1, u"m.image"_s}, {"info"_L1, QJsonObject{{"w"_L1, -5}, {"h"_L1, 1e300}, {"size"_L1, u"big"_s}}}}, u"image"_s, {});
    }
    void kinds()
    {
        QFETCH(QJsonObject, content);
        QFETCH(QJsonObject, more);
        QFETCH(QString, kind);
        QFETCH(QString, text);
        const QVariantMap m = shown(content, more);
        QCOMPARE(m.value(u"body_case"_s).toString(), kind);
        QCOMPARE(m.value(u"text"_s).toString(), text);
        QVERIFY(m.contains(kind));
    }

    // the one line for a chat's row and a notification is never empty for what
    // can be seen
    void fallbacks()
    {
        for (const char *t : {"m.image", "m.video", "m.audio", "m.file"})
            QVERIFY(!shown({{"msgtype"_L1, QString::fromLatin1(t)}, {"body"_L1, u"x"_s}}).value(u"fallback"_s).toString().isEmpty());
        const QVariantMap gone = shown({{"msgtype"_L1, u"m.notice"_s}, {"body"_L1, u"Attachment no longer available a.pdf\n\nread it"_s}}, {{"unsupported"_L1, u"gone"_s}});
        QVERIFY(gone.value(u"fallback"_s).toString().contains(u"a.pdf"_s) && gone.value(u"fallback"_s).toString().endsWith(u"read it"_s));
    }

    void edited()
    {
        const QVariantMap m = shown({{"msgtype"_L1, u"m.text"_s}, {"body"_L1, u"old"_s}},
                                    {{"edited"_L1, QJsonObject{{"msgtype"_L1, u"m.text"_s}, {"body"_L1, u"new"_s}}}});
        QCOMPARE(m.value(u"text"_s).toString(), u"new"_s);
        QVERIFY(m.value(u"edited"_s).toBool());
    }

    // nothing of a deleted one is left to read, whatever came with it
    void deleted()
    {
        const QVariantMap m = shown({{"msgtype"_L1, u"m.text"_s}, {"body"_L1, u"S3CRET"_s}},
                                    {{"redacted"_L1, true}, {"edited"_L1, QJsonObject{{"body"_L1, u"S3CRET"_s}}}});
        QVERIFY(m.value(u"revoked"_s).toBool());
        QVERIFY(!QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(m)).toJson()).contains("S3CRET"_L1));
    }

    void quoteAndReactions()
    {
        const QVariantMap m = shown({{"msgtype"_L1, u"m.text"_s}, {"body"_L1, u"x"_s}},
            {{"reply_to"_L1, QJsonObject{{"id"_L1, u"k0"_s}, {"sender"_L1, u"marco"_s}, {"sender_name"_L1, u"Marco"_s}, {"preview"_L1, QString(u"m.text:"_s + QString(5000, u'a'))}}},
             {"reactions"_L1, QJsonArray{QJsonObject{{"key"_L1, u"\u2764"_s}, {"count"_L1, 3}, {"me"_L1, true}}, QJsonObject{{"key"_L1, u"x"_s}, {"count"_L1, -1}}, 7}}});
        const QVariantMap q = m.value(u"reply_to"_s).toMap();
        QVERIFY(q.value(u"message_id"_s).toString().endsWith(u"k0"_s));
        QCOMPARE(q.value(u"sender"_s).toMap().value(u"name"_s).toString(), u"Marco"_s);
        QVERIFY(q.value(u"text"_s).toString().size() <= 300);
        const QVariantMap r = m.value(u"reaction_counts"_s).toList().value(0).toMap();
        QCOMPARE(r.value(u"count"_s).toInt(), 3);
        QVERIFY(r.value(u"mine"_s).toBool());
    }

    // the waveform in bars of 0 to 100, whatever is in it
    void waveform()
    {
        const QVariantMap m = shown({{"msgtype"_L1, u"m.audio"_s}, {"body"_L1, u"v"_s}, {"org.matrix.msc3245.voice"_L1, QJsonObject()},
                                     {"org.matrix.msc1767.audio"_L1, QJsonObject{{"duration"_L1, 2500}, {"waveform"_L1, QJsonArray{0, 512, 1024, -7, 2000000, u"x"_s}}}}});
        const QVariantMap v = m.value(u"voice"_s).toMap();
        QCOMPARE(v.value(u"waveform"_s).toList(), (QVariantList{0, 50, 100, 0, 100, 0}));
        QCOMPARE(v.value(u"media"_s).toMap().value(u"duration_ms"_s).toInt(), 2500);
    }

    // formatted text keeps its formatting, and nothing that loads or runs
    void html()
    {
        const auto of = [this](const QString &h) {
            return shown({{"msgtype"_L1, u"m.text"_s}, {"body"_L1, u"x"_s}, {"format"_L1, u"org.matrix.custom.html"_s}, {"formatted_body"_L1, h}}).value(u"text_html"_s).toString();
        };
        QCOMPARE(of(u"a <B class=\"x\">b</B><br/>c &lt; d"_s), u"a <b>b</b><br>c &lt; d"_s);
        QCOMPARE(of(u"<a title='x' href=\"https://example.com/?a=1&amp;b=2\">b</a>"_s), u"<a href=\"https://example.com/?a=1&amp;b=2\">b</a>"_s);
        QCOMPARE(of(u"<mx-reply>who <b>wrote</b></mx-reply>1 < 2 <3 <b"_s), u"1 &lt; 2 &lt;3 &lt;b"_s);
        QVERIFY(!of(u"<a href=\"file:///etc/passwd\">b</a>"_s).contains("href"_L1));
        QVERIFY(!of(u"<a href='javascript:x'>b</a>"_s).contains("href"_L1));
        for (const QString &bad : {u"<img src=\"https://x.invalid/track.png\">"_s, u"<script>x()</script>"_s, u"<table background=\"file:///etc/x\"><tr><td>a"_s,
                                   u"<IMG SRC='x'>"_s, u"<img/src=x>"_s, u"<<img src=x>img src=x>"_s}) {
            const QString out = of(bad);
            QVERIFY2(!out.contains("<img"_L1, Qt::CaseInsensitive) && !out.contains("<script"_L1, Qt::CaseInsensitive) && !out.contains("background"_L1), qPrintable(out));
        }
    }

    // ---- Protobuf and QML's values

    void thereAndBack()
    {
        whatevr::v2::MessageRow row;
        row.set_id("m1");
        row.set_from_me(true);
        row.set_t_ms(1767225600123);
        row.set_status(whatevr::v2::MESSAGE_STATUS_READ);
        row.mutable_sender()->set_name("Zażółć");
        auto *voice = row.mutable_voice();
        voice->set_waveform(std::string("\0\x64", 2));
        row.add_reaction_counts()->set_count(4000000000u);
        QVariantMap map = pb::toVariant(row);
        QCOMPARE(map.value(u"status"_s).toString(), u"MESSAGE_STATUS_READ"_s);
        QCOMPARE(map.value(u"body_case"_s).toString(), u"voice"_s);
        QVERIFY(!map.contains(u"image"_s) && !map.contains(u"reply_to"_s));
        // (what toVariant() adds for QML, and bytes it gives as numbers)
        map.removeIf([](const auto &it) { return it.key().endsWith(u"_case"_s); });
        map.remove(u"voice"_s);
        whatevr::v2::MessageRow back;
        QString error;
        QVERIFY2(pb::fromVariant(map, &back, &error), qPrintable(error));
        row.clear_voice();
        QCOMPARE(back.SerializeAsString(), row.SerializeAsString());
    }

    void refused_data()
    {
        QTest::addColumn<QVariantMap>("map");
        QTest::newRow("no such field") << QVariantMap{{u"nothing"_s, 1}};
        QTest::newRow("no such enum value") << QVariantMap{{u"status"_s, u"MESSAGE_STATUS_X"_s}};
        QTest::newRow("words for a number") << QVariantMap{{u"t_ms"_s, u"soon"_s}};
        QTest::newRow("no number") << QVariantMap{{u"t_ms"_s, std::nan("")}};
        QTest::newRow("too large") << QVariantMap{{u"t_ms"_s, 1e300}};
        QTest::newRow("too large for its type") << QVariantMap{{u"reaction_counts"_s, QVariantList{QVariantMap{{u"count"_s, 1e12}}}}};
        QTest::newRow("negative") << QVariantMap{{u"reaction_counts"_s, QVariantList{QVariantMap{{u"count"_s, -1}}}}};
        QTest::newRow("deep inside") << QVariantMap{{u"sender"_s, QVariantMap{{u"nothing"_s, 1}}}};
    }
    void refused()
    {
        QFETCH(QVariantMap, map);
        whatevr::v2::MessageRow row;
        QString error;
        QVERIFY(!pb::fromVariant(map, &row, &error));
        QVERIFY(!error.isEmpty());
    }
};

QTEST_MAIN(TestMessageKinds)
#include "tst_messagekinds.moc"
