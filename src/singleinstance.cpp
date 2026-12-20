#include "singleinstance.h"

#include <QLocalServer>
#include <QLocalSocket>

SingleInstance::SingleInstance(const QString &name, QObject *parent)
    : QObject(parent)
{
    {
        QLocalSocket other;
        other.connectToServer(name);
        if (other.waitForConnected(500)) {
            other.write("activate\n");
            other.waitForBytesWritten(500);
            other.disconnectFromServer();
            return; // not the first
        }
    }
    m_server = new QLocalServer(this);
    // only this user's programs may connect
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server->listen(name)) {
        // a name left behind by one that crashed (on Unix a stale socket file)
        QLocalServer::removeServer(name);
        m_server->listen(name);
    }
    m_primary = true;
    connect(m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *s = m_server->nextPendingConnection()) {
            connect(s, &QLocalSocket::readyRead, this, [this, s] {
                if (s->readAll().startsWith("activate"))
                    Q_EMIT activateRequested();
                s->disconnectFromServer();
            });
            connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
        }
    });
}
