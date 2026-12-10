#include "service.h"

#include "bridge.h"
#include "client.h"
#include "telegram.h"

#include <QRegularExpression>

#include <QJSEngine>
#include <QRandomGenerator>

Service *Service::byName(const QString &name)
{
    if (name == telegram)
        return TelegramClient::instance();
    if (name == whatsapp)
        return Client::instance();
    if (Bridges *b = Bridges::instance())
        return b->client(name);
    return nullptr;
}

QString Service::nameForId(const QString &id)
{
    if (id.startsWith(QLatin1String("tg:")))
        return QString(telegram);
    if (Bridges *b = Bridges::instance())
        if (BridgeClient *c = b->forId(id))
            return c->network();
    // WhatsApp's IDs have no network prefix, but a JID can hold a colon
    // ("48600111222:12@s.whatsapp.net", a device). An unknown prefix of
    // letters ("xy:...") is another network's: unavailable, not WhatsApp's
    static const QRegularExpression foreign(QStringLiteral("^[a-z][a-z0-9_-]*:"));
    if (foreign.match(id).hasMatch())
        return {};
    return QString(whatsapp);
}

QString Service::nameForParams(const QVariantMap &params)
{
    for (const char *key : {"chat_id", "message_id", "up_to_message_id"}) {
        const QString id = params.value(QLatin1String(key)).toString();
        if (!id.isEmpty())
            return nameForId(id);
    }
    return QString(whatsapp);
}

double Messenger::call(const QString &method, const QVariantMap &params, const QJSValue &callback)
{
    return callOn(Service::nameForParams(params), method, params, callback);
}

double Messenger::callOn(const QString &service, const QString &method, const QVariantMap &params,
                         const QJSValue &callback)
{
    if (Service *s = Service::byName(service))
        return s->call(method, params, callback);
    if (callback.isCallable()) {
        QJSValue cb = callback;
        if (QJSEngine *e = qjsEngine(this))
            cb.call({QJSValue(QJSValue::NullValue),
                     e->toScriptValue(QVariantMap{{QStringLiteral("code"), QStringLiteral("ERROR_CODE_UNAVAILABLE")},
                                                  {QStringLiteral("message"), QStringLiteral("no such service: %1").arg(service)}})});
    }
    return 0;
}

QString Messenger::newKey() const
{
    const quint64 a = QRandomGenerator::system()->generate64();
    const quint64 b = QRandomGenerator::system()->generate64();
    return QString::number(a, 16) + QString::number(b, 16);
}

QColor Messenger::colorOf(const QString &service)
{
    // each network's colour; WhatsApp's green for anything else
    static const QHash<QString, QColor> colors = {
        {QStringLiteral("telegram"),  QColor(0x2a, 0x8f, 0xd6)},
        {QStringLiteral("messenger"), QColor(0x8a, 0x3f, 0xfc)},
        {QStringLiteral("instagram"), QColor(0xd6, 0x29, 0x76)},
        {QStringLiteral("demo"),      QColor(0x7f, 0x8c, 0x8d)},
    };
    return colors.value(service, QColor(0x25, 0xa3, 0x5a));
}
