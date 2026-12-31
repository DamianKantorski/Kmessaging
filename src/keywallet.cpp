#include "keywallet.h"

#include <QFile>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSettings>

#include "platform.h"

using namespace Qt::StringLiterals;

namespace {
KeyWallet *s_wallet = nullptr;

QSettings store()
{
    return QSettings(u"kmessaging"_s, u"settings"_s);
}
}

KeyWallet::KeyWallet(QObject *parent)
    : QObject(parent)
{
    s_wallet = this;
    m_enabled = ::store().value(u"keysInWallet"_s, false).toBool();
    m_secrets = Platform::get().secrets();
    m_available = m_secrets && m_secrets->available();
}

KeyWallet::~KeyWallet()
{
    if (s_wallet == this)
        s_wallet = nullptr;
}

KeyWallet *KeyWallet::create(QQmlEngine *, QJSEngine *)
{
    auto *w = s_wallet ? s_wallet : new KeyWallet(nullptr);
    QQmlEngine::setObjectOwnership(w, QQmlEngine::CppOwnership);
    return w;
}

KeyWallet *KeyWallet::instance()
{
    return s_wallet;
}

void KeyWallet::setEnabled(bool on)
{
    if (m_enabled == on)
        return;
    m_enabled = on;
    ::store().setValue(u"keysInWallet"_s, on);
    setError({});
    Q_EMIT enabledChanged();
}

void KeyWallet::setError(const QString &e)
{
    if (m_error == e)
        return;
    m_error = e;
    Q_EMIT errorChanged();
}

void KeyWallet::read(const QString &name, std::function<void(Status, const QByteArray &)> done)
{
    if (!m_secrets) {
        done(Failed, {});
        return;
    }
    m_secrets->read(name, [done = std::move(done)](SecretStore::Status s, const QByteArray &v) {
        done(s == SecretStore::Found ? Found : s == SecretStore::Missing ? Missing : Failed, v);
    });
}

void KeyWallet::store(const QString &name, const QByteArray &key, std::function<void(bool)> done)
{
    if (m_secrets)
        m_secrets->store(name, u"Kmessaging: "_s + name, key, std::move(done));
    else
        done(false);
}

void KeyWallet::remove(const QString &name)
{
    if (m_secrets)
        m_secrets->remove(name);
}

QByteArray KeyWallet::newKey()
{
    QByteArray k(32, '\0');
    QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(k.data()),
                                         reinterpret_cast<quint32 *>(k.data() + k.size()));
    return k;
}

QString KeyWallet::newEntry(const QString &what)
{
    return what + u'-' + QString::number(QRandomGenerator::system()->generate64(), 16);
}

QString KeyWallet::entryOf(const QString &dir)
{
    QFile f(dir + QLatin1StringView(kMarker));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(200)).trimmed() : QString();
}

bool KeyWallet::setEntry(const QString &dir, const QString &name)
{
    const QString path = dir + QLatin1StringView(kMarker);
    if (name.isEmpty())
        return !QFile::exists(path) || QFile::remove(path);
    // whole or not at all
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(name.toUtf8() + '\n') > 0 && f.commit();
}
