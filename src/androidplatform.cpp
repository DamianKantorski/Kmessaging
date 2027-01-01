#include "androidplatform.h"

#include "crashwatch.h"

#include <QFileInfo>
#include <QDateTime>
#include <QThreadPool>
#include <QCoreApplication>
#include <QDir>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QPointer>
#include <QScreen>
#include <QStandardPaths>
#include <QtPlugin>
#include <QtCore/private/qjnihelpers_p.h>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

// HEIC pictures (androidheif.cpp)
Q_IMPORT_PLUGIN(AndroidHeifPlugin)

void tellChat(const QString &chat, const QString &text)
{
    auto *p = AndroidPlatform::instance();
    if (!p)
        return;
    if (!text.isEmpty() && !p->m_listened)
        p->m_answers.append({chat, text});
    else if (!text.isEmpty())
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

void onPicked(JNIEnv *env, jclass, jstring paths, jboolean shot)
{
    const QStringList files = fromJava(env, paths).split(u'\n', Qt::SkipEmptyParts);
    QMetaObject::invokeMethod(qApp, [files, shot] {
        if (auto *p = AndroidPlatform::instance(); p && !files.isEmpty())
            Q_EMIT p->picked(files, shot);
    }, Qt::QueuedConnection);
}

void onUpdateSaid(JNIEnv *env, jclass, jint what, jstring why)
{
    const QString text = fromJava(env, why);
    QMetaObject::invokeMethod(qApp, [what, text] {
        if (auto *p = AndroidPlatform::instance())
            Q_EMIT p->updateSaid(what, text);
    }, Qt::QueuedConnection);
}

void onTextSize(JNIEnv *, jclass)
{
    QMetaObject::invokeMethod(qApp, &AndroidPlatform::followTextSize, Qt::QueuedConnection);
}

void onQuit(JNIEnv *, jclass)
{
    // (not quit(): that asks the windows first, and one may refuse)
    QMetaObject::invokeMethod(qApp, [] { QCoreApplication::exit(0); }, Qt::QueuedConnection);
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
                                       {"filesPicked", "(Ljava/lang/String;Z)V", reinterpret_cast<void *>(onPicked)},
                                       {"updateSaid", "(ILjava/lang/String;)V", reinterpret_cast<void *>(onUpdateSaid)},
                                       {"textSize", "()V", reinterpret_cast<void *>(onTextSize)},
                                       {"quit", "()V", reinterpret_cast<void *>(onQuit)}});
}

AndroidPlatform::~AndroidPlatform()
{
    s_instance = nullptr;
}

QString AndroidPlatform::listen()
{
    m_listened = true;
    for (const auto &[chat, text] : std::exchange(m_answers, {}))
        Q_EMIT answered(chat, text);
    return std::exchange(m_asked, {});
}

WebLogin *AndroidPlatform::openWebLogin(const QByteArray &request, QObject *parent)
{
    return new WebLoginActivity(request, parent);
}

void AndroidPlatform::followTextSize()
{
    // 16 sp, the size of the system's own lists and messages; Kirigami's
    // spaces and the chats' sizes follow from it
    constexpr double kBody = 16;
    const QScreen *screen = QGuiApplication::primaryScreen();
    const QJniObject config = context().callObjectMethod("getResources", "()Landroid/content/res/Resources;")
                                  .callObjectMethod("getConfiguration", "()Landroid/content/res/Configuration;");
    if (QJniEnvironment().checkAndClearExceptions() || !config.isValid() || !screen)
        return;
    // (at twice the size nothing would fit beside anything)
    const double scale = std::clamp(double(config.getField<jfloat>("fontScale")), 0.8, 1.6);
    QFont f = QGuiApplication::font();
    // Samsung's own, which its system and apps are written in; what Android
    // calls the default there is still Roboto
    if (const QString own = u"One UI Sans APP VF"_s; QFontDatabase::hasFamily(own))
        f.setFamily(own);
    // (in points: some sizes are worked out from them)
    f.setPointSizeF(kBody * scale * 72.0 / screen->logicalDotsPerInchY());
    if (f != QGuiApplication::font())
        QGuiApplication::setFont(f);
}

void AndroidPlatform::colorBars(const QColor &color)
{
    QJniObject::callStaticMethod<void>(kClass, "colorBars", "(Landroid/content/Context;IZ)V", context().object(), jint(color.rgb()),
                                       jboolean(color.lightnessF() >= 0.5));
}

bool AndroidPlatform::leftAlone()
{
    const bool r = QJniObject::callStaticMethod<jboolean>(kClass, "isLeftAlone", "(Landroid/content/Context;)Z", context().object());
    return !QJniEnvironment().checkAndClearExceptions() && r;
}

void AndroidPlatform::askToBeLeftAlone()
{
    QJniObject::callStaticMethod<void>(kClass, "askToBeLeftAlone", "(Landroid/content/Context;)V", context().object());
    QJniEnvironment().checkAndClearExceptions();
}

QString AndroidPlatform::ownBackgroundSwitch()
{
    const QString maker = QJniObject::getStaticObjectField<jstring>("android/os/Build", "MANUFACTURER").toString();
    for (const QLatin1StringView one : {"OPPO"_L1, "realme"_L1, "OnePlus"_L1})
        if (maker.compare(one, Qt::CaseInsensitive) == 0)
            return one;
    return {};
}

void AndroidPlatform::openAppDetails()
{
    QJniObject::callStaticMethod<void>(kClass, "openAppDetails", "(Landroid/content/Context;)V", context().object());
    QJniEnvironment().checkAndClearExceptions();
}

void AndroidPlatform::inService()
{
    // Android's main thread waits, in QtService, for the program to say what
    // it answers a bind with. Qt means it to be said by QAndroidService, an
    // application object without Gui; ours has Gui, whose clipboard waits for
    // that main thread as it is made: said first, neither waits for ever.
    // (CoreService answers a bind itself, this is never asked)
    static struct : QtAndroidPrivate::OnBindListener {
        jobject onBind(jobject) override { return nullptr; }
    } nothing;
    // (as its constructor does: one waits for what the other ends)
    QtAndroidPrivate::acuqireServiceSetup(0);
    QtAndroidPrivate::setOnBindListener(&nothing);
}

// what was picked or taken to be sent, two days after
static void sweepPicked()
{
    const QDateTime old = QDateTime::currentDateTime().addDays(-2);
    for (const QString &name : {u"/picked"_s, u"/camera"_s}) {
        const QDir dir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + name);
        for (const QFileInfo &f : dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot))
            if (f.lastModified() < old)
                f.isDir() ? QDir(f.filePath()).removeRecursively() : QFile::remove(f.filePath());
    }
}

void AndroidPlatform::ready()
{
    QThreadPool::globalInstance()->start(&sweepPicked);
    QJniObject::callStaticMethod<void>(kClass, "coreIsUp", "(Landroid/content/Context;)V", context().object());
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

void AndroidPlatform::loginCode(const QString &title, const QString &body)
{
    QJniObject::callStaticMethod<void>(kClass, "loginCode", "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)V", context().object(),
                                       jstr(title).object<jstring>(), jstr(body).object<jstring>());
    QJniEnvironment().checkAndClearExceptions();
}

bool AndroidPlatform::otherApp(const QString &packages, bool open)
{
    const bool there = QJniObject::callStaticMethod<jboolean>(kClass, "otherApp", "(Landroid/content/Context;Ljava/lang/String;Z)Z", context().object(),
                                                              jstr(packages).object<jstring>(), jboolean(open));
    return !QJniEnvironment().checkAndClearExceptions() && there;
}

void AndroidPlatform::keepLit(bool on)
{
    QJniObject::callStaticMethod<void>(kClass, "keepLit", "(Landroid/content/Context;Z)V", context().object(), jboolean(on));
    QJniEnvironment().checkAndClearExceptions();
}

void AndroidPlatform::installUpdate(const QString &path)
{
    QJniObject::callStaticMethod<void>(kClass, "installUpdate", "(Landroid/content/Context;Ljava/lang/String;)V", context().object(), jstr(path).object<jstring>());
    QJniEnvironment().checkAndClearExceptions();
}

bool AndroidPlatform::metered()
{
    const bool yes = QJniObject::callStaticMethod<jboolean>(kClass, "isMetered", "(Landroid/content/Context;)Z", context().object());
    return QJniEnvironment().checkAndClearExceptions() || yes;
}

bool AndroidPlatform::pickMedia()
{
    const bool ok = QJniObject::callStaticMethod<jboolean>(kClass, "pickMedia", "(Landroid/content/Context;)Z", context().object());
    return !QJniEnvironment().checkAndClearExceptions() && ok;
}

bool AndroidPlatform::shoot(bool film)
{
    const bool ok = QJniObject::callStaticMethod<jboolean>(kClass, "shoot", "(Landroid/content/Context;Z)Z", context().object(), jboolean(film));
    return !QJniEnvironment().checkAndClearExceptions() && ok;
}

bool AndroidPlatform::toGallery(const QString &path, const QString &mime)
{
    const bool ok = QJniObject::callStaticMethod<jboolean>(kClass, "toGallery", "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Z",
                                                           context().object(), jstr(path).object<jstring>(), jstr(mime).object<jstring>());
    return !QJniEnvironment().checkAndClearExceptions() && ok;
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
