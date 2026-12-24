// The Secret Service's D-Bus types, for secretservice.cpp and its test.
#pragma once

#include <QByteArray>
#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QString>

// (oayays)
struct DBusSecret {
    QDBusObjectPath session;
    QByteArray parameters;
    QByteArray value;
    QString contentType;
};
Q_DECLARE_METATYPE(DBusSecret)
QDBusArgument &operator<<(QDBusArgument &a, const DBusSecret &s);
const QDBusArgument &operator>>(const QDBusArgument &a, DBusSecret &s);

using SecretAttributes = QMap<QString, QString>;

// one Prompt object's answer
class SecretPrompt : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    bool settled = false;

public Q_SLOTS:
    void completed(bool dismissed, const QDBusVariant &result);

Q_SIGNALS:
    void done(bool dismissed, const QVariant &result);
};
