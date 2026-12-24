// Changing the networks' databases to a newer library's form (dbcopies.h), as
// the settings page sees it: whether to ask first, and the copies made.
#pragma once

#include <QObject>
#include <QQmlEngine>

class Migrations : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // before a database is changed, ask (older versions of the app can't
    // open it afterwards); off by default, as a copy is made anyway
    Q_PROPERTY(bool ask READ ask WRITE setAsk NOTIFY askChanged)
    Q_PROPERTY(qint64 copiesBytes READ copiesBytes NOTIFY copiesChanged)

public:
    using QObject::QObject;

    static bool asks();
    bool ask() const { return asks(); }
    void setAsk(bool on);
    qint64 copiesBytes() const { return m_bytes; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void removeCopies();

Q_SIGNALS:
    void askChanged();
    void copiesChanged();

private:
    qint64 m_bytes = 0;
};
