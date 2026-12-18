#pragma once

#include <QObject>

class QLocalServer;

// One instance where there is no D-Bus (Windows): the first one listens on a
// local socket (a named pipe there); a second start finds it, asks it to come
// to the front and quits. Both flavours use the same name, as they share the
// D-Bus name on Linux, so the two never run at once.
class SingleInstance : public QObject
{
    Q_OBJECT
public:
    explicit SingleInstance(const QString &name, QObject *parent = nullptr);
    // false: another instance runs (and was asked to come up); quit
    bool isPrimary() const { return m_primary; }

Q_SIGNALS:
    void activateRequested();

private:
    QLocalServer *m_server = nullptr;
    bool m_primary = false;
};
