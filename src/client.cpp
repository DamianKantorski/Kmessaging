#include "client.h"

#include <QVersionNumber>

#include "pbconvert.h"
#include "view.h"

#include "whatevr/v2/frame.pb.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJSEngine>
#include <QLoggingCategory>
#include <QRandomGenerator>
#include <QStandardPaths>

#if defined(Q_OS_LINUX)
#include <csignal>
#include <sys/prctl.h>
#endif

Q_LOGGING_CATEGORY(lcClient, "whatevr.client")

namespace v2 = whatevr::v2;
using google::protobuf::FieldDescriptor;

namespace {
Client *s_instance = nullptr;
constexpr qsizetype kMaxFrame = 16 * 1024 * 1024;

QString defaultSocket()
{
    const QByteArray env = qgetenv("WHATEVR_SOCKET");
    if (!env.isEmpty())
        return QString::fromLocal8Bit(env);
    QString rt = QString::fromLocal8Bit(qgetenv("XDG_RUNTIME_DIR"));
    if (rt.isEmpty())
        rt = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return QDir(rt).filePath(QStringLiteral("whatevr/whatevrd.sock"));
}

QByteArray encodeVarint(quint64 n)
{
    QByteArray out;
    while (n > 0x7F) {
        out.append(char((n & 0x7F) | 0x80));
        n >>= 7;
    }
    out.append(char(n));
    return out;
}
} // namespace

Client::Client(QObject *parent)
    : Service(parent)
    , m_path(defaultSocket())
{
    s_instance = this;
    connect(&m_sock, &QLocalSocket::connected, this, &Client::onConnected);
    connect(&m_sock, &QLocalSocket::disconnected, this, &Client::onDisconnected);
    connect(&m_sock, &QLocalSocket::readyRead, this, &Client::onReadyRead);
    m_startsDaemon = QFile::exists(QStringLiteral("/.flatpak-info")) || qEnvironmentVariableIntValue("KMESSAGING_START_DAEMON") == 1;
    connect(&m_sock, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError e) {
        setError(m_sock.errorString());
        const bool absent = e == QLocalSocket::ServerNotFoundError || e == QLocalSocket::ConnectionRefusedError;
        if (absent && m_startsDaemon && !m_daemon)
            startDaemon();
        if (m_sock.state() == QLocalSocket::UnconnectedState)
            m_retry.start();
    });
    connect(qApp, &QCoreApplication::aboutToQuit, this, &Client::stopDaemon);
    m_retry.setSingleShot(true);
    m_retry.setInterval(2000);
    connect(&m_retry, &QTimer::timeout, this, &Client::tryConnect);
    QTimer::singleShot(0, this, &Client::tryConnect);
}

Client::~Client()
{
    // the socket, a member, would report its closing to us half gone
    disconnect(&m_sock, nullptr, this, nullptr);
    m_sock.abort();
    m_pending.clear();
    stopDaemon();
    if (s_instance == this)
        s_instance = nullptr;
}

Client *Client::create(QQmlEngine *engine, QJSEngine *)
{
    auto *c = s_instance ? s_instance : new Client(nullptr);
    QQmlEngine::setObjectOwnership(c, QQmlEngine::CppOwnership);
    c->m_engine = engine;
    return c;
}

Client *Client::instance()
{
    return s_instance;
}

void Client::setError(const QString &e)
{
    if (m_lastError == e)
        return;
    m_lastError = e;
    Q_EMIT lastErrorChanged();
}

void Client::startDaemon()
{
    // a daemon that keeps dying (a broken store, a bad build) is not
    // restarted forever: the error shows instead
    if (m_daemonStarts >= 5)
        return;
    QString exe = QStandardPaths::findExecutable(QStringLiteral("whatevrd"), {QCoreApplication::applicationDirPath()});
    if (exe.isEmpty())
        exe = QStandardPaths::findExecutable(QStringLiteral("whatevrd"));
    if (exe.isEmpty()) {
        qCWarning(lcClient) << "whatevrd not found";
        return;
    }
    ++m_daemonStarts;
    m_daemon = new QProcess(this);
    m_daemon->setProcessChannelMode(QProcess::ForwardedChannels);
#if defined(Q_OS_LINUX)
    // ends with the app however the app ends, a kill included
    m_daemon->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGTERM); });
#endif
    connect(m_daemon, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        qCWarning(lcClient) << "whatevrd exited" << code << status;
        m_daemon->deleteLater();
        m_daemon = nullptr;
    });
    qCInfo(lcClient) << "starting" << exe;
    m_daemon->start(exe, {});
    // the socket shows up quickly: try again soon rather than in 2 s
    QTimer::singleShot(300, this, &Client::tryConnect);
}

void Client::stopDaemon()
{
    if (!m_daemon)
        return;
    QProcess *d = std::exchange(m_daemon, nullptr);
    d->disconnect(this);
    d->terminate();
    if (!d->waitForFinished(5000))
        d->kill();
    d->deleteLater();
}

void Client::tryConnect()
{
    if (m_sock.state() != QLocalSocket::UnconnectedState)
        return;
    m_buf.clear();
    m_sock.connectToServer(m_path);
}

void Client::onConnected()
{
    if (!m_engine)
        m_engine = qjsEngine(this);
    qCInfo(lcClient) << "connected to" << m_path;
    v2::Request req;
    auto *h = req.mutable_hello();
    h->set_client("kmessaging");
    h->set_protocol(2);
    h->set_frontend_id("kmessaging");
    m_helloId = sendRequest(req, {QStringLiteral("hello"), {}, {}});
}

void Client::onDisconnected()
{
    qCInfo(lcClient) << "disconnected";
    const bool was = m_ready;
    m_ready = false;
    m_subs.clear();
    // fail whatever was waiting
    const auto pending = std::exchange(m_pending, {});
    for (const auto &p : pending) {
        const QVariantMap err{{QStringLiteral("code"), QStringLiteral("ERROR_CODE_NOT_CONNECTED")},
                              {QStringLiteral("message"), QStringLiteral("disconnected")}};
        if (p.callback.isCallable() && m_engine) {
            QJSValue cb = p.callback;
            cb.call({QJSValue(QJSValue::NullValue), m_engine->toScriptValue(err)});
        }
        if (p.reply)
            p.reply({}, err);
    }
    if (was) {
        Q_EMIT connectedChanged();
        Q_EMIT serviceConnectedChanged();
    }
    m_retry.start();
}

quint64 Client::sendRequest(v2::Request &req, Pending pending)
{
    const quint64 id = m_nextId++;
    req.set_id(id);
    v2::Frame frame;
    *frame.mutable_request() = req;
    std::string body;
    frame.SerializeToString(&body);
    QByteArray out = encodeVarint(body.size());
    out.append(body.data(), qsizetype(body.size()));
    m_pending.insert(id, std::move(pending));
    m_sock.write(out);
    return id;
}

double Client::call(const QString &method, const QVariantMap &params, const QJSValue &callback)
{
    return callImpl(method, params, callback, {});
}

void Client::call(const QString &method, const QVariantMap &params, Reply reply)
{
    callImpl(method, params, QJSValue(), std::move(reply));
}

double Client::callImpl(const QString &method, const QVariantMap &params, const QJSValue &callback, Reply reply)
{
    auto fail = [&](const QString &code, const QString &msg) {
        QVariantMap err{{QStringLiteral("code"), code}, {QStringLiteral("message"), msg}};
        qCWarning(lcClient) << method << code << msg;
        Q_EMIT requestFailed(method, err);
        if (callback.isCallable() && m_engine) {
            QJSValue cb = callback;
            cb.call({QJSValue(QJSValue::NullValue), m_engine->toScriptValue(err)});
        }
        if (reply)
            reply({}, err);
        return 0.0;
    };
    if (!m_ready)
        return fail(QStringLiteral("ERROR_CODE_NOT_CONNECTED"), QStringLiteral("not connected to whatevrd"));

    v2::Request req;
    const auto *d = req.GetDescriptor();
    const QByteArray name = method.toUtf8();
    const auto *f = d->FindFieldByName(std::string_view(name.constData(), size_t(name.size())));
    if (!f || !f->real_containing_oneof() || f->cpp_type() != FieldDescriptor::CPPTYPE_MESSAGE)
        return fail(QStringLiteral("ERROR_CODE_UNKNOWN_METHOD"), method);
    QString err;
    if (!pb::fromVariant(params, req.GetReflection()->MutableMessage(&req, f), &err))
        return fail(QStringLiteral("ERROR_CODE_INVALID_PARAMS"), err);
    return double(sendRequest(req, {method, callback, {}, std::move(reply)}));
}

QString Client::newKey() const
{
    quint64 a = QRandomGenerator::system()->generate64();
    quint64 b = QRandomGenerator::system()->generate64();
    return QString::number(a, 16) + QString::number(b, 16);
}

quint64 Client::subscribe(View *view, const QString &viewName, const QVariantMap &params, uint limit)
{
    if (!m_ready)
        return 0;
    v2::Request req;
    auto *s = req.mutable_subscribe();
    s->set_limit(limit);
    const auto *d = s->GetDescriptor();
    const QByteArray name = viewName.toUtf8();
    const auto *f = d->FindFieldByName(std::string_view(name.constData(), size_t(name.size())));
    if (!f || !f->real_containing_oneof()) {
        qCWarning(lcClient) << "unknown view" << viewName;
        return 0;
    }
    QString err;
    if (!pb::fromVariant(params, s->GetReflection()->MutableMessage(s, f), &err)) {
        qCWarning(lcClient) << "bad view params" << viewName << err;
        return 0;
    }
    return sendRequest(req, {QStringLiteral("subscribe"), {}, view});
}

void Client::unsubscribe(quint64 sub)
{
    if (!sub)
        return;
    m_subs.remove(sub);
    if (!m_ready)
        return;
    v2::Request req;
    req.mutable_unsubscribe()->set_sub(sub);
    sendRequest(req, {QStringLiteral("unsubscribe"), {}, {}});
}

void Client::extend(quint64 sub, uint count, bool older)
{
    if (!m_ready || !sub)
        return;
    v2::Request req;
    auto *e = req.mutable_extend();
    e->set_sub(sub);
    e->set_count(count);
    e->set_direction(older ? v2::DIRECTION_OLDER : v2::DIRECTION_NEWER);
    sendRequest(req, {QStringLiteral("extend"), {}, {}});
}

void Client::onReadyRead()
{
    m_buf.append(m_sock.readAll());
    for (;;) {
        quint64 len = 0;
        int shift = 0;
        qsizetype pos = 0;
        bool complete = false;
        while (pos < m_buf.size() && shift < 64) {
            const auto b = quint8(m_buf.at(pos++));
            len |= quint64(b & 0x7F) << shift;
            shift += 7;
            if (b < 0x80) {
                complete = true;
                break;
            }
        }
        if (!complete)
            return;
        if (len > quint64(kMaxFrame)) {
            qCWarning(lcClient) << "frame too large" << len;
            m_sock.abort();
            return;
        }
        if (m_buf.size() - pos < qsizetype(len))
            return;
        v2::Frame frame;
        if (!frame.ParseFromArray(m_buf.constData() + pos, int(len)))
            qCWarning(lcClient) << "bad frame";
        else
            handleFrame(frame);
        m_buf.remove(0, pos + qsizetype(len));
    }
}

void Client::handleFrame(const v2::Frame &frame)
{
    if (frame.has_response()) {
        handleResponse(frame.response());
        return;
    }
    if (!frame.has_event())
        return;
    const auto &ev = frame.event();
    switch (ev.event_case()) {
    case v2::Event::kUpdate: {
        const auto &u = ev.update();
        if (auto view = m_subs.value(u.sub()))
            view->applyUpdate(u);
        break;
    }
    case v2::Event::kOpenChat:
        Q_EMIT openChatRequested(pb::qstr(ev.open_chat().chat_id()));
        break;
    case v2::Event::kActivate:
        Q_EMIT activateRequested();
        break;
    case v2::Event::kMediaStreamUpdate:
        Q_EMIT mediaStreamUpdate(pb::toVariant(ev.media_stream_update()));
        break;
    default:
        break;
    }
}

void Client::handleResponse(const v2::Response &resp)
{
    const Pending p = m_pending.take(resp.id());

    if (resp.id() == m_helloId) {
        if (resp.has_error()) {
            setError(pb::qstr(resp.error().message()));
            m_sock.disconnectFromServer();
            return;
        }
        const auto &h = resp.hello();
        m_version = pb::qstr(h.version());
        m_features.clear();
        for (const auto &f : h.features())
            m_features << pb::qstr(f);
        m_ready = true;
        setError({});
        qCInfo(lcClient) << "hello:" << pb::qstr(h.daemon()) << m_version;
        Q_EMIT connectedChanged();
        Q_EMIT serviceConnectedChanged();
        return;
    }

    if (p.method == QLatin1String("subscribe")) {
        if (resp.has_subscribe() && p.view) {
            m_subs.insert(resp.subscribe().sub(), p.view);
            p.view->subscribed(resp.subscribe().sub(), pb::qstr(resp.subscribe().anchor_id()));
        } else if (resp.has_error()) {
            qCWarning(lcClient) << "subscribe failed:" << pb::qstr(resp.error().message());
            if (p.view) {
                const QVariantMap err = pb::toVariant(resp.error());
                p.view->subscribeFailed(err.value(QStringLiteral("code")).toString(),
                                        err.value(QStringLiteral("message")).toString());
            }
        }
        return;
    }

    QVariant result;
    QVariant error;
    if (resp.has_error()) {
        error = pb::toVariant(resp.error());
        qCWarning(lcClient) << p.method << "failed:" << pb::qstr(resp.error().message());
        Q_EMIT requestFailed(p.method, error.toMap());
    } else {
        const auto *r = resp.GetReflection();
        const auto *o = resp.GetDescriptor()->FindOneofByName("result");
        if (const auto *f = r->GetOneofFieldDescriptor(resp, o))
            result = pb::toVariant(r->GetMessage(resp, f));
        else
            result = QVariantMap();
    }
    if (p.callback.isCallable() && m_engine) {
        QJSValue cb = p.callback;
        const QJSValue res = result.isValid() ? m_engine->toScriptValue(result) : QJSValue(QJSValue::NullValue);
        const QJSValue errv = error.isValid() ? m_engine->toScriptValue(error) : QJSValue(QJSValue::NullValue);
        const QJSValue ret = cb.call({res, errv});
        if (ret.isError())
            qCWarning(lcClient) << "callback error:" << ret.toString();
    }
    if (p.reply)
        p.reply(result.toMap(), error.toMap());
}

bool Client::daemonAtLeast(const QString &version) const
{
    const QVersionNumber have = QVersionNumber::fromString(m_version);
    return !have.isNull() && have >= QVersionNumber::fromString(version);
}
