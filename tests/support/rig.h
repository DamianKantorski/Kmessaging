// The networks' client code (src/bridge, src/view) against a bridge the test
// plays (fakebridge.cpp): what it asks can be looked at, answered late, in
// another order, with an error, or never.
#pragma once

#include "bridge/bridge.h"
#include "platform.h"
#include "view.h"

#include <QAbstractItemModelTester>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibrary>
#include <QSignalSpy>
#include <QTest>

#include <memory>
#include <string>

using namespace Qt::StringLiterals;

class FakePlatform : public Platform
{
public:
    QStringList bridgeLibraries() const override { return {QStringLiteral(FAKE_BRIDGE)}; }
};

struct Asked {
    qint64 id = 0;
    QString method;
    QJsonObject params;
};

// a message as the bridge's rows have it
inline QJsonObject message(const QString &id, qint64 ts, const QString &body = u"text"_s, qint64 seq = 0, const QString &room = u"r1"_s)
{
    return {{"id"_L1, id}, {"room"_L1, room}, {"ts"_L1, ts}, {"seq"_L1, seq ? seq : ts}, {"sender"_L1, u"anna"_s},
            {"sender_name"_L1, u"Anna"_s}, {"type"_L1, u"m.room.message"_s},
            {"content"_L1, QJsonObject{{"msgtype"_L1, u"m.text"_s}, {"body"_L1, body}}}};
}

inline QJsonObject mine(const QString &id, qint64 ts, const QString &status, const QString &room = u"r1"_s)
{
    QJsonObject m = message(id, ts, u"mine"_s, 0, room);
    m["from_me"_L1] = true;
    m["status"_L1] = status;
    return m;
}

inline QJsonObject room(const QString &id, const QString &name, qint64 last = 1, int unread = 0)
{
    return {{"id"_L1, id}, {"name"_L1, name}, {"last_ts"_L1, last}, {"is_dm"_L1, true}, {"unread"_L1, unread}};
}

class Rig
{
public:
    explicit Rig(const QString &network = u"whatsapp"_s, qint64 start = 1)
        : m_lib(QStringLiteral(FAKE_BRIDGE))
        , m_network(network)
    {
        Platform::set(&m_platform);
        m_lib.load();
        at<void(int64_t)>("fake_reset")(start);
        bridges = std::make_unique<Bridges>(nullptr);
        client = bridges->client(network);
    }
    ~Rig()
    {
        views.clear();
        bridges.reset();
        Platform::set(nullptr);
    }

    template<typename F> F *at(const char *name) { return reinterpret_cast<F *>(m_lib.resolve(name)); }

    void say(const QJsonObject &o) { sayRaw(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
    bool sayRaw(const QByteArray &raw)
    {
        const bool heard = at<bool(const char *, int32_t)>("fake_say")(raw.constData(), int32_t(raw.size()));
        QCoreApplication::processEvents();
        return heard;
    }
    void update(const QString &kind, QJsonObject o = {})
    {
        o["update"_L1] = kind;
        o["network"_L1] = m_network;
        say(o);
    }
    void reply(const Asked &a, const QJsonObject &result) { say({{"id"_L1, a.id}, {"result"_L1, result}}); }
    void fail(const Asked &a, const QString &code = u"internal"_s) { say({{"id"_L1, a.id}, {"error"_L1, QJsonObject{{"code"_L1, code}, {"message"_L1, code}}}}); }

    // the next one asked with this method (others before it wait); id 0: none
    Asked asked(const QString &method)
    {
        for (int i = 0; i < 100; ++i) {
            QCoreApplication::processEvents();
            std::string raw;
            while (at<bool(std::string *)>("fake_asked")(&raw)) {
                const QJsonObject o = QJsonDocument::fromJson(QByteArray::fromStdString(raw)).object();
                m_waiting << Asked{qint64(o["id"_L1].toDouble()), o["method"_L1].toString(), o["params"_L1].toObject()};
            }
            for (qsizetype n = 0; n < m_waiting.size(); ++n)
                if (m_waiting[n].method == method)
                    return m_waiting.takeAt(n);
            QTest::qWait(i < 10 ? 0 : 1);
        }
        return {};
    }
    bool nothingAsked(const QString &method)
    {
        QTest::qWait(20);
        return asked(method).id == 0;
    }

    QJsonObject helloWith(const QStringList &accounts, const QString &state = u"CONNECTED"_s) const
    {
        QJsonArray logins;
        for (const QString &a : accounts)
            logins << QJsonObject{{"id"_L1, a}, {"name"_L1, a}, {"state"_L1, state}};
        return {{"networks"_L1, QJsonArray{QJsonObject{{"name"_L1, m_network}, {"logins"_L1, logins}}}}};
    }
    // the bridge is up, with this account and these chats
    void up(const QJsonArray &rooms = {room(u"r1"_s, u"Anna"_s), room(u"r2"_s, u"Marco"_s)}, const QString &account = u"me"_s)
    {
        QTRY_VERIFY(at<int()>("fake_started")() > 0);
        say({{"update"_L1, u"ready"_s}, {"api"_L1, 1000}});
        reply(asked(u"hello"_s), helloWith({account}));
        reply(asked(u"chats"_s), {{"chats"_L1, rooms}});
    }

    // a view as QML makes it, watched by Qt's own checks of a model
    View *view(const QString &kind, const QVariantMap &params = {}, int limit = 3)
    {
        auto v = std::make_shared<View>();
        new QAbstractItemModelTester(v.get(), strict ? QAbstractItemModelTester::FailureReportingMode::Fatal
                                                      : QAbstractItemModelTester::FailureReportingMode::QtTest, v.get());
        v->setService(m_network);
        v->setView(kind);
        v->setParams(params);
        v->setLimit(limit);
        v->componentComplete();
        views << v;
        return v.get();
    }
    View *messages(const QString &room = u"r1"_s, int limit = 3) { return view(u"messages"_s, {{u"chat_id"_s, key(room)}}, limit); }
    QString key(const QString &room) const { return client->chatKey(room); }

    static QStringList ids(const View *v)
    {
        QStringList out;
        for (int i = 0; i < v->count(); ++i)
            out << v->data(v->index(i), View::IdRole).toString().section(u'/', 1);
        return out;
    }
    static QJsonObject page(const QJsonArray &newestFirst, bool more) { return {{"events"_L1, newestFirst}, {"more"_L1, more}}; }

    bool strict = false; // a wrong model ends the program (fuzz/bridge.cpp)
    std::unique_ptr<Bridges> bridges;
    BridgeClient *client = nullptr;
    QList<std::shared_ptr<View>> views;

private:
    FakePlatform m_platform;
    QLibrary m_lib;
    QString m_network;
    QList<Asked> m_waiting;
};
