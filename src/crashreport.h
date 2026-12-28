// The last crash (crashwatch.h), for the window that says so.
#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>

class CrashReport : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // what the dying process said: the reason and the call stack
    Q_PROPERTY(QString text READ text CONSTANT)
    // it was the bridge (Go), not the app's own code
    Q_PROPERTY(bool inBridge READ inBridge CONSTANT)
    // shown by a process of its own, the app is gone; else by the app that
    // was started again
    Q_PROPERTY(bool alone READ alone CONSTANT)

public:
    explicit CrashReport(QObject *parent = nullptr);

    QString text() const { return m_text; }
    bool inBridge() const;
    bool alone() const;

    // the app again; this window's process ends
    Q_INVOKABLE void startAgain() const;

private:
    QString m_text;
};
