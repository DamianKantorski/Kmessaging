#include "androidplatform.h"

#include "accountdirs.h"
#include "crashwatch.h"

#include <QCoreApplication>
#include <QDir>
#include <QJniEnvironment>
#include <QJniObject>
#include <QPointer>
#include <QStandardPaths>

#include <utility>

using namespace Qt::StringLiterals;

void tellChat(const QString &chat, const QString &text)
{
    auto *p = AndroidPlatform::instance();
    if (!p)
        return;
    if (!text.isEmpty())
        Q_EMIT p->answered(chat, text);
    else if (p->m_listened)
        Q_EMIT p->chatAsked(chat);
    else
        p->m_asked = chat;
}

namespace
{
constexpr char kClass[] = "io/github/damiankantorski/kmessaging/Native";

QJniObject context()
{
    return QJniObject(QNativeInterface::QAndroidApplication::context());
}

QJniObject jstr(const QString &s)
{
    return QJniObject::fromString(s);
}

// secrets.xml, each encrypted by a key the keystore keeps and never gives out
class Keystore : public SecretStore
{
public:
    void read(const QString &name, std::function<void(Status, const QByteArray &)> done) override
    {
        // null: failed; empty: there is none
        const QJniObject r = QJniObject::callStaticObjectMethod(kClass, "readSecret", "(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;",
                                                                context().object(), jstr(name).object<jstring>());
        if (QJniEnvironment().checkAndClearExceptions() || !r.isValid())
            done(Failed, {});
        else if (const QString v = r.toString(); v.isEmpty())
            done(Missing, {});
        else
            done(Found, QByteArray::fromBase64(v.toLatin1()));
    }
    void store(const QString &name, const QString &, const QByteArray &value, std::function<void(bool)> done) override
    {
        const bool ok = QJniObject::callStaticMethod<jboolean>(kClass, "storeSecret",
                                                               "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Z", context().object(),
                                                               jstr(name).object<jstring>(), jstr(QString::fromLatin1(value.toBase64())).object<jstring>());
        done(!QJniEnvironment().checkAndClearExceptions() && ok);
    }
    void remove(const QString &name) override
    {
        QJniObject::callStaticMethod<void>(kClass, "removeSecret", "(Landroid/content/Context;Ljava/lang/String;)V", context().object(),
                                           jstr(name).object<jstring>());
        QJniEnvironment().checkAndClearExceptions();
    }
};

class WebLoginActivity;
QPointer<WebLoginActivity> s_login;

// LoginActivity.java: one at a time
class WebLoginActivity : public WebLogin
{
public:
    WebLoginActivity(const QByteArray &request, QObject *parent)
        : WebLogin(parent)
    {
        s_login = this;
        QJniObject::callStaticMethod<void>(kClass, "openLogin", "(Landroid/content/Context;Ljava/lang/String;)V", context().object(),
                                           jstr(QString::fromUtf8(request)).object<jstring>());
        QJniEnvironment().checkAndClearExceptions();
    }
    ~WebLoginActivity() override
    {
        if (!m_done)
            QJniObject::callStaticMethod<void>(kClass, "closeLogin", "()V");
    }
    void end(const QByteArray &answer)
    {
        m_done = true;
        Q_EMIT finished(answer, answer.isEmpty() ? u"closed"_s : QString());
    }

private:
    bool m_done = false;
};

QString fromJava(JNIEnv *env, jstring s)
{
    if (!s)
        return {};
    const jchar *c = env->GetStringChars(s, nullptr);
    const QString r = QString::fromUtf16(reinterpret_cast<const char16_t *>(c), env->GetStringLength(s));
    env->ReleaseStringChars(s, c);
    return r;
}

// from Java, on its threads
void onLogin(JNIEnv *env, jclass, jstring answer)
{
    const QByteArray a = fromJava(env, answer).toUtf8();
    QMetaObject::invokeMethod(qApp, [a] {
        if (s_login)
            s_login->end(a);
    }, Qt::QueuedConnection);
}

void onChat(JNIEnv *env, jclass, jstring chat, jstring text)
{
    const QString c = fromJava(env, chat), t = fromJava(env, text);
    QMetaObject::invokeMethod(qApp, [c, t] { tellChat(c, t); }, Qt::QueuedConnection);
}

void onQuit(JNIEnv *, jclass)
{
    QMetaObject::invokeMethod(qApp, [] { QCoreApplication::quit(); }, Qt::QueuedConnection);
}
}

AndroidPlatform *AndroidPlatform::s_instance = nullptr;

AndroidPlatform::AndroidPlatform()
    : m_secrets(std::make_unique<Keystore>())
{
    s_instance = this;
    QJniEnvironment env;
    env.registerNativeMethods(kClass, {{"loginDone", "(Ljava/lang/String;)V", reinterpret_cast<void *>(onLogin)},
                                       {"chatFromNotification", "(Ljava/lang/String;Ljava/lang/String;)V", reinterpret_cast<void *>(onChat)},
                                       {"quit", "()V", reinterpret_cast<void *>(onQuit)}});
}

AndroidPlatform::~AndroidPlatform()
{
    s_instance = nullptr;
}

QString AndroidPlatform::listen()
{
    m_listened = true;
    return std::exchange(m_asked, {});
}

WebLogin *AndroidPlatform::openWebLogin(const QByteArray &request, QObject *parent)
{
    return new WebLoginActivity(request, parent);
}

void AndroidPlatform::beforeBridge()
{
    // comes back once the service's own bridge has closed its databases
    QJniObject::callStaticMethod<void>(kClass, "appTakesBridge", "(Landroid/content/Context;Ljava/lang/String;)V", context().object(),
                                       jstr(accountdirs::bridged(QStringLiteral(KMESSAGING_BRIDGED))).object<jstring>());
    QJniEnvironment().checkAndClearExceptions();
}

QString AndroidPlatform::crashFile() const
{
    return crashwatch::file();
}

QString AndroidPlatform::copyOf(const QUrl &document)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/picked"_s;
    QDir().mkpath(dir);
    const QJniObject r = QJniObject::callStaticObjectMethod(kClass, "copyDocument",
                                                            "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
                                                            context().object(), jstr(document.toString(QUrl::FullyEncoded)).object<jstring>(),
                                                            jstr(dir).object<jstring>());
    return QJniEnvironment().checkAndClearExceptions() || !r.isValid() ? QString() : r.toString();
}

void AndroidPlatform::open(const QString &path, const QString &mime)
{
    QJniObject::callStaticMethod<void>(kClass, "openFile", "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)V", context().object(),
                                       jstr(path).object<jstring>(), jstr(mime).object<jstring>());
    QJniEnvironment().checkAndClearExceptions();
}

void AndroidPlatform::notify(const QString &chat, const QString &title, const QString &body, const QString &avatar, bool sound)
{
    QJniObject::callStaticMethod<void>(kClass, "notify",
                                       "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Z)V",
                                       context().object(), jstr(chat).object<jstring>(), jstr(title).object<jstring>(), jstr(body).object<jstring>(),
                                       jstr(avatar).object<jstring>(), jboolean(sound));
    QJniEnvironment().checkAndClearExceptions();
}

void AndroidPlatform::closeNotification(const QString &chat)
{
    QJniObject::callStaticMethod<void>(kClass, "closeNotification", "(Landroid/content/Context;Ljava/lang/String;)V", context().object(),
                                       jstr(chat).object<jstring>());
    QJniEnvironment().checkAndClearExceptions();
}
