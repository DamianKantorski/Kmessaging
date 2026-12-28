#include "service.h"

#include "bridge/bridge.h"
#include "linked/linkedchats.h"
#include "session/session.h"
#include "telegram/telegram.h"


#include <QJSEngine>
#include <QRandomGenerator>

Service *Service::byName(const QString &name)
{
    if (name == telegram)
        return TelegramClient::instance();
    if (name == SessionClient::name)
        return SessionClient::instance();
    if (name == LinkedChats::name)
        return LinkedChats::instance();
    // WhatsApp too goes through kmessaging-bridged
    if (Bridges *b = Bridges::instance())
        return b->client(name);
    return nullptr;
}

QString Service::nameForId(const QString &id)
{
    if (id.startsWith(QLatin1String("tg:")))
        return QString(telegram);
    if (id.startsWith(QLatin1String("se:")))
        return QString(SessionClient::name);
    if (id.startsWith(linked::kPrefix))
        return QString(LinkedChats::name);
    if (Bridges *b = Bridges::instance())
        if (BridgeClient *c = b->forId(id))
            return c->network();
    // an id of no network this app has (a whatevrd WhatsApp id of 0.2, in a
    // tab or draft kept from then)
    return {};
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

QStringList Service::retryIds(const QVariantMap &params)
{
    const QStringList ids = params.value(QStringLiteral("message_ids")).toStringList();
    return ids.isEmpty() ? QStringList{params.value(QStringLiteral("message_id")).toString()} : ids;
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

QString Messenger::makeKey()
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
        {QStringLiteral("signal"),    QColor(0x3b, 0x45, 0xfd)},
        {QStringLiteral("session"),   QColor(0xf5, 0x7c, 0x00)},  // orange: green is WhatsApp's
        {QStringLiteral("linked"),    QColor(0x5b, 0x6b, 0x82)},  // of none: slate
        {QStringLiteral("demo"),      QColor(0x7f, 0x8c, 0x8d)},
    };
    return colors.value(service, QColor(0x25, 0xa3, 0x5a));
}

bool Messenger::can(const QString &service, const QString &feature) const
{
    if (service == SessionClient::name)
        return SessionClient::instance() && SessionClient::instance()->can(feature);
    // the bridged networks: WhatsApp's extras by name, the common things all
    static const QStringList bridgeExtras{QStringLiteral("star"), QStringLiteral("delete_for_me"),
                                          QStringLiteral("played"), QStringLiteral("presence")};
    if (Bridges *b = Bridges::instance())
        if (BridgeClient *c = b->client(service))
            return !bridgeExtras.contains(feature) || c->can(feature);
    // Telegram has them all
    return true;
}
