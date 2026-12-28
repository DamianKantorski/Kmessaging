// One messaging service (WhatsApp through whatevrd, Telegram through TDLib)
// as the rest of the app sees it: views it can feed (chats, chat, messages,
// self, ...) and methods it runs (send_text, chat_mark_read, ...), both in
// whatevrd's shapes, so QML draws either without knowing which it is.
//
// Ids say where they belong: a Telegram chat is "tg:<id>", its messages
// "tg:<chat>/<message>"; "ln:<id>" is several networks' chats linked in one
// (linked/linkedchats.h).
#pragma once

#include <QJSValue>
#include <QColor>
#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

#include <functional>

class View;

class Service : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // callback(result, error): error is {code, message} or empty
    using Reply = std::function<void(const QVariantMap &result, const QVariantMap &error)>;

    virtual QString serviceName() const = 0;
    virtual bool isConnected() const = 0;
    // the messages kept here can be read; the account may be logged out
    virtual bool keepsHistory() const { return isConnected(); }

    virtual quint64 subscribe(View *view, const QString &viewName, const QVariantMap &params, uint limit) = 0;
    virtual void unsubscribe(quint64 sub) = 0;
    virtual void extend(quint64 sub, uint count, bool older) = 0;

    virtual double call(const QString &method, const QVariantMap &params, const QJSValue &callback) = 0;
    virtual void call(const QString &method, const QVariantMap &params, Reply reply) = 0;

    // how many of each thing it keeps in memory, for the log (memorylog.h):
    // numbers only
    virtual QString memoryCounts() const { return {}; }

    static constexpr QLatin1StringView whatsapp{"whatsapp"};
    static constexpr QLatin1StringView telegram{"telegram"};

    // by name ("whatsapp", "telegram")
    static Service *byName(const QString &name);
    // the service an id belongs to
    static QString nameForId(const QString &id);
    // the service a method or a view's params point at: their chat_id,
    // message_id or up_to_message_id
    static QString nameForParams(const QVariantMap &params);
    // the messages a send_retry is about, in order: message_ids, all of one
    // chat, or the one message_id
    static QStringList retryIds(const QVariantMap &params);

Q_SIGNALS:
    // connected, or gone; views resubscribe
    void serviceConnectedChanged();
};

// The services for QML: Messenger.call() goes wherever its ids point, and
// Messenger.callOn("telegram", ...) where it is told.
class Messenger : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    Q_INVOKABLE double call(const QString &method, const QVariantMap &params = {},
                            const QJSValue &callback = QJSValue());
    Q_INVOKABLE double callOn(const QString &service, const QString &method, const QVariantMap &params = {},
                              const QJSValue &callback = QJSValue());
    Q_INVOKABLE QString serviceOf(const QString &id) const { return Service::nameForId(id); }
    // what a service does beyond the common things ("star", "media", ...)
    Q_INVOKABLE bool can(const QString &service, const QString &feature) const;
    Q_INVOKABLE QString newKey() const { return makeKey(); }
    // a fresh key for a send (its echo is matched by it)
    static QString makeKey();
    // each service's own colour: the rail, chat tabs and chat headers
    Q_INVOKABLE static QColor colorOf(const QString &service);
    Q_INVOKABLE static QColor colorForId(const QString &id) { return colorOf(Service::nameForId(id)); }
};
