// The connection to whatevrd: framing, hello, requests and view routing.
#pragma once

#include "service.h"

#include <QHash>
#include <QJSValue>
#include <QLocalSocket>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QQmlEngine>
#include <QTimer>

#include <functional>

class View;

namespace whatevr::v2 {
class Frame;
class Response;
class ViewUpdate;
class Request;
}

class Client : public Service
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString daemonVersion READ daemonVersion NOTIFY connectedChanged)
    Q_PROPERTY(QStringList features READ features NOTIFY connectedChanged)
    Q_PROPERTY(QString socketPath READ socketPath CONSTANT)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    // no default argument: QML would then build its own second copy
    // instead of taking this one from create()
    explicit Client(QObject *parent);
    ~Client() override;

    static Client *create(QQmlEngine *engine, QJSEngine *);
    static Client *instance();

    bool connected() const { return m_ready; }
    QString daemonVersion() const { return m_version; }
    // the daemon is this version or newer (dotted numbers; false unknown)
    Q_INVOKABLE bool daemonAtLeast(const QString &version) const;
    QStringList features() const { return m_features; }
    QString socketPath() const { return m_path; }
    QString lastError() const { return m_lastError; }

    // Runs one method by its oneof arm name ("send_text", "chat_mark_read",
    // ...). callback(result, error): result is the response's result arm as
    // a map ({} for done), error is {code, message} or null.
    Q_INVOKABLE double call(const QString &method, const QVariantMap &params = {},
                            const QJSValue &callback = QJSValue()) override;

    // The same for C++: reply(result, error), error empty on success.
    void call(const QString &method, const QVariantMap &params, Reply reply) override;

    QString serviceName() const override { return QString(whatsapp); }
    bool isConnected() const override { return m_ready; }

    // A random key for sends (dedup across reconnects).
    Q_INVOKABLE QString newKey() const;

    // used by View
    quint64 subscribe(View *view, const QString &viewName, const QVariantMap &params, uint limit) override;
    void unsubscribe(quint64 sub) override;
    void extend(quint64 sub, uint count, bool older) override;

Q_SIGNALS:
    void connectedChanged();
    void lastErrorChanged();
    void openChatRequested(const QString &chatId);
    void activateRequested();
    void mediaStreamUpdate(const QVariantMap &update);
    void requestFailed(const QString &method, const QVariantMap &error);

private:
    struct Pending {
        QString method;
        QJSValue callback;
        QPointer<View> view; // for subscribe
        Reply reply = {};    // for C++ callers
    };

    double callImpl(const QString &method, const QVariantMap &params, const QJSValue &callback, Reply reply);

    void tryConnect();
    void onConnected();
    void onDisconnected();
    void onReadyRead();
    void handleFrame(const whatevr::v2::Frame &frame);
    void handleResponse(const whatevr::v2::Response &resp);
    quint64 sendRequest(whatevr::v2::Request &req, Pending pending);
    void setError(const QString &e);

    QLocalSocket m_sock;
    QTimer m_retry;

    // Inside a Flatpak there is no systemd user unit to start whatevrd: the
    // app runs its bundled copy itself, for as long as the app runs.
    // KMESSAGING_START_DAEMON=1 does the same outside one.
    void startDaemon();
    void stopDaemon();
    bool m_startsDaemon = false;
    QProcess *m_daemon = nullptr;
    int m_daemonStarts = 0;
    QByteArray m_buf;
    QString m_path;
    QString m_version;
    QStringList m_features;
    QString m_lastError;
    bool m_ready = false;
    quint64 m_nextId = 1;
    quint64 m_helloId = 0;
    QHash<quint64, Pending> m_pending;
    QHash<quint64, QPointer<View>> m_subs;
    QJSEngine *m_engine = nullptr;
};
