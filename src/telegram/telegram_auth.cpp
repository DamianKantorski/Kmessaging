#include "telegram_p.h"

#include "accountdirs.h"
#include "keywallet.h"

#include <QDir>

static const QString kKeyFor = u"telegram"_s;

void TelegramClient::sendParameters()
{
    if (!hasApiKey()) {
        setAuth(u"api"_s);
        return;
    }
    if (!hasDatabase())
        openNew();
    else if (const QString entry = KeyWallet::entryOf(m_dir); !entry.isEmpty())
        openWithWalletKey(entry);
    else
        sendParametersWith({}, [this] { keyFailed(tr("Telegram's database has a key that is not known here.")); });
}

bool TelegramClient::hasDatabase() const
{
    // (.new: TDLib was cut short writing it anew, and goes on from it)
    return QFileInfo::exists(m_dir + u"/db/td.binlog"_s) || QFileInfo::exists(m_dir + u"/db/td.binlog.new"_s);
}

// no account here yet: its database gets the key from the start
void TelegramClient::openNew()
{
    KeyWallet *w = KeyWallet::instance();
    // the entry of the account that was logged out: its database is gone
    if (const QString old = KeyWallet::entryOf(m_dir); !old.isEmpty() && w && KeyWallet::setEntry(m_dir, {}))
        w->remove(old);
    setKeyInWallet(false);
    dbcopies::removeCopies(database());
    accountdirs::note(m_dir, false);
    const auto plain = [this] {
        sendParametersWith({}, [this] { keyFailed(tr("Telegram's database has a key that is not known here.")); });
    };
    if (!w || !w->enabled()) {
        plain();
        return;
    }
    setAuth(u"starting"_s);
    const QByteArray key = KeyWallet::newKey();
    const QString entry = KeyWallet::newEntry(kKeyFor);
    const int round = ++m_keyRound;
    w->store(entry, key, [this, w, key, entry, plain, round](bool ok) {
        if (round != m_keyRound)
            return;
        QDir().mkpath(m_dir);
        if (!ok || !KeyWallet::setEntry(m_dir, entry)) {
            // tried again once logged in (applyKeyPolicy)
            w->setError(tr("The wallet did not take Telegram's key."));
            plain();
            return;
        }
        setKeyInWallet(true);
        sendParametersWith(key, [this] { keyFailed(tr("Telegram's database has a key that is not known here.")); });
    });
}

void TelegramClient::openWithWalletKey(const QString &entry)
{
    KeyWallet *w = KeyWallet::instance();
    if (!w) {
        keyFailed(tr("There is no wallet here to give the key of Telegram's database."));
        return;
    }
    setAuth(u"starting"_s);
    const int round = ++m_keyRound;
    w->read(entry, [this, round](KeyWallet::Status s, const QByteArray &key) {
        if (round != m_keyRound)
            return;
        if (s == KeyWallet::Failed) {
            keyFailed(tr("The key of Telegram's database is in the wallet, and the wallet could not be opened."));
            return;
        }
        const auto unknown = [this] {
            keyFailed(tr("The wallet has no key that opens Telegram's database."));
        };
        // no key there, or a wrong one: a change to the wallet that was cut
        // short leaves the database as it was, without a key
        const auto withoutKey = [this, unknown] {
            setKeyInWallet(false);
            sendParametersWith({}, unknown);
        };
        if (s == KeyWallet::Missing) {
            withoutKey();
            return;
        }
        setKeyInWallet(true);
        sendParametersWith(key, withoutKey);
    });
}

void TelegramClient::keyFailed(const QString &why)
{
    qCWarning(lcTg) << "the database's key:" << why;
    setKeyInWallet(false);
    setError(why);
    setAuth(u"key"_s);
}

void TelegramClient::setKeyInWallet(bool in)
{
    if (m_keyInWallet == in)
        return;
    m_keyInWallet = in;
    Q_EMIT keyInWalletChanged();
}

void TelegramClient::retryKey()
{
    if (m_auth != "key"_L1)
        return;
    setError({});
    setAuth(u"starting"_s);
    sendParameters();
}

void TelegramClient::startOver()
{
    if (m_auth != "key"_L1)
        return;
    // kept, not deleted, as the wallet may come back; the name of its entry
    // there goes along, before anything moves
    const QString entry = KeyWallet::entryOf(m_dir);
    const QString aside = m_dir + u"/db.locked-"_s + QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss"_s);
    if ((!entry.isEmpty() && !KeyWallet::setEntry(m_dir + u"/db"_s, entry))
        || !QDir().rename(m_dir + u"/db"_s, aside) || !KeyWallet::setEntry(m_dir, {})) {
        setError(tr("Telegram's database could not be moved aside."));
        return;
    }
    setError({});
    setAuth(u"starting"_s);
    sendParameters();
}

void TelegramClient::applyKeyPolicy()
{
    KeyWallet *w = KeyWallet::instance();
    // (TDLib changes the key of a logged in account only)
    if (!w || !isConnected() || m_keyBusy)
        return;
    if (w->enabled() == m_keyInWallet) {
        // what a change cut short left behind
        if (const QString left = KeyWallet::entryOf(m_dir);
            !m_keyInWallet && !left.isEmpty() && KeyWallet::setEntry(m_dir, {}))
            w->remove(left);
        return;
    }
    m_keyBusy = true;
    const int round = ++m_keyRound;
    const auto end = [this, w](const QString &error) {
        m_keyBusy = false;
        if (!error.isEmpty())
            w->setError(error);
        else
            applyKeyPolicy(); // the switch may have been turned back meanwhile
    };
    const auto change = [this](const QByteArray &key, Callback done) {
        send(QJsonObject{{"@type"_L1, u"setDatabaseEncryptionKey"_s},
                         {"new_encryption_key"_L1, QString::fromLatin1(key.toBase64())}}, std::move(done));
    };
    if (!w->enabled()) {
        change({}, [this, end](const QJsonObject &r) {
            if (type(r) == "error"_L1) {
                end(tr("Telegram did not change its database's key: %1").arg(str(r, "message"_L1)));
                return;
            }
            // (applyKeyPolicy, called again, clears the entry)
            setKeyInWallet(false);
            // copies have the earlier key, which now goes from the wallet
            dbcopies::removeCopies(database());
            end({});
        });
        return;
    }
    const QByteArray key = KeyWallet::newKey();
    const QString before = KeyWallet::entryOf(m_dir);
    const QString entry = KeyWallet::newEntry(kKeyFor);
    w->store(entry, key, [this, w, key, before, entry, round, change, end](bool ok) {
        // logged out, or closed, while the wallet asked
        if (round != m_keyRound || !isConnected()) {
            if (ok)
                w->remove(entry);
            return;
        }
        // the marker before the change: from then on the wallet is asked,
        // whatever happens in between
        if (!ok || !KeyWallet::setEntry(m_dir, entry)) {
            end(tr("The wallet did not take Telegram's key."));
            return;
        }
        // (one left by a change cut short; the database has no key now)
        if (!before.isEmpty())
            w->remove(before);
        change(key, [this, end](const QJsonObject &r) {
            if (type(r) == "error"_L1) {
                end(tr("Telegram did not change its database's key: %1").arg(str(r, "message"_L1)));
                return;
            }
            setKeyInWallet(true);
            // copies from before have no key at all
            dbcopies::removeCopies(database());
            end({});
        });
    });
}

void TelegramClient::sendParametersWith(const QByteArray &key, std::function<void()> wrongKey)
{
    QSettings st(u"kmessaging"_s, u"settings"_s);
    int apiId = st.value(u"telegram/apiId"_s).toInt();
    QString apiHash = st.value(u"telegram/apiHash"_s).toString();
    if (apiId <= 0 || apiHash.isEmpty()) {
        apiId = qEnvironmentVariableIntValue("KMESSAGING_TG_API_ID");
        apiHash = qEnvironmentVariable("KMESSAGING_TG_API_HASH");
    }
    if (apiId <= 0 || apiHash.isEmpty()) {
        apiId = KMESSAGING_TG_API_ID;
        apiHash = QStringLiteral(KMESSAGING_TG_API_HASH);
    }
    QDir().mkpath(m_dir);
    const QJsonObject p{
        {"@type"_L1, u"setTdlibParameters"_s},
        {"use_test_dc"_L1, qEnvironmentVariableIntValue("KMESSAGING_TG_TEST_DC") == 1},
        {"database_directory"_L1, m_dir + u"/db"_s},
        {"files_directory"_L1, m_dir + u"/files"_s},
        {"database_encryption_key"_L1, QString::fromLatin1(key.toBase64())},
        {"use_file_database"_L1, true},
        {"use_chat_info_database"_L1, true},
        {"use_message_database"_L1, true},
        {"use_secret_chats"_L1, false},
        {"api_id"_L1, apiId},
        {"api_hash"_L1, apiHash},
        {"system_language_code"_L1, QLocale().name().section(u'_', 0, 0)},
        {"device_model"_L1, QSysInfo::machineHostName().isEmpty() ? u"PC"_s : QSysInfo::machineHostName()},
        {"system_version"_L1, QSysInfo::prettyProductName()},
        {"application_version"_L1, QStringLiteral("Kmessaging " KMESSAGING_VERSION)},
    };
    // the database is our TDLib's from here on: an older one may not open it
    if (const QString error = dbcopies::begin(database(), m_migrate); !error.isEmpty()) {
        setError(error);
        setAuth(u"error"_s);
        return;
    }
    send(p, [this, wrongKey = std::move(wrongKey)](const QJsonObject &r) {
        if (type(r) != "error"_L1) {
            if (m_migrate)
                dbcopies::ended(database());
            m_migrate = false;
        } else {
            // nothing was changed, or not all of it
            if (m_migrate)
                dbcopies::undo(database());
            // TDLib leaves the database alone then, and waits for another try
            if (str(r, "message"_L1).contains("encryption key"_L1, Qt::CaseInsensitive)) {
                wrongKey();
                return;
            }
            setError(str(r, "message"_L1));
            setAuth(u"api"_s);
        }
    });
}

void TelegramClient::onAuthState(const QJsonObject &state)
{
    const QString t = type(state);
    if (t == "authorizationStateWaitTdlibParameters"_L1) {
        sendParameters();
    } else if (t == "authorizationStateWaitPhoneNumber"_L1) {
        if (m_phoneLogin) {
            setAuth(u"phone"_s);
        } else {
            // straight to the QR code; the phone number stays one click away
            setAuth(u"starting"_s);
            send(QJsonObject{{"@type"_L1, u"requestQrCodeAuthentication"_s}, {"other_user_ids"_L1, QJsonArray()}},
                 [this](const QJsonObject &r) {
                     if (type(r) == "error"_L1) {
                         setError(str(r, "message"_L1));
                         m_phoneLogin = true;
                         setAuth(u"phone"_s);
                     }
                 });
        }
    } else if (t == "authorizationStateWaitOtherDeviceConfirmation"_L1) {
        m_qrLink = str(state, "link"_L1);
        setAuth(u"qr"_s);
        Q_EMIT authStateChanged();
    } else if (t == "authorizationStateWaitCode"_L1) {
        const QJsonObject info = obj(state, "code_info"_L1);
        const QJsonObject ct = obj(info, "type"_L1);
        const QString ctt = type(ct);
        m_codeLength = ct.value("length"_L1).toInt();
        // where the code went; the calls (several kinds) by their name
        static const QHash<QString, const char *> via = {
            {u"authenticationCodeTypeTelegramMessage"_s, QT_TRANSLATE_NOOP("TelegramClient", "to the Telegram app on your other device")},
            {u"authenticationCodeTypeSms"_s,             QT_TRANSLATE_NOOP("TelegramClient", "by SMS")},
            {u"authenticationCodeTypeSmsWord"_s,         QT_TRANSLATE_NOOP("TelegramClient", "by SMS")},
            {u"authenticationCodeTypeSmsPhrase"_s,       QT_TRANSLATE_NOOP("TelegramClient", "by SMS")},
            {u"authenticationCodeTypeFragment"_s,        QT_TRANSLATE_NOOP("TelegramClient", "through fragment.com")},
        };
        if (const auto it = via.constFind(ctt); it != via.cend())
            m_codeVia = QCoreApplication::translate("TelegramClient", it.value());
        else if (ctt.contains("Call"_L1))
            m_codeVia = tr("by a phone call");
        else
            m_codeVia = tr("in Telegram");
        setAuth(u"code"_s);
        Q_EMIT authStateChanged();
    } else if (t == "authorizationStateWaitPassword"_L1) {
        m_passwordHint = str(state, "password_hint"_L1);
        setAuth(u"password"_s);
        Q_EMIT authStateChanged();
    } else if (t == "authorizationStateWaitEmailAddress"_L1 || t == "authorizationStateWaitEmailCode"_L1) {
        setAuth(u"email"_s);
    } else if (t == "authorizationStateWaitRegistration"_L1) {
        setAuth(u"register"_s);
    } else if (t == "authorizationStateReady"_L1) {
        setError({});
        send(QJsonObject{{"@type"_L1, u"getMe"_s}}, [this](const QJsonObject &me) {
            if (type(me) != "user"_L1)
                return;
            m_myId = num(me, "id"_L1);
            putUser(me);
            for (Sub &s : m_subs)
                if (s.kind == "self"_L1)
                    sendSelf(s);
        });
        loadChats(u"chatListMain"_s);
        loadChats(u"chatListArchive"_s);
        m_loadedLists.clear();
        loadFolders();
        m_phoneLogin = false;
        setAuth(u"ready"_s);
        accountdirs::note(m_dir, true);
        applyKeyPolicy();
    } else if (t == "authorizationStateLoggingOut"_L1 || t == "authorizationStateClosing"_L1) {
        setAuth(u"closing"_s);
    } else if (t == "authorizationStateClosed"_L1) {
        // logged out (here or from another device): start over, empty
        m_client = 0;
        ++m_keyRound;
        m_keyBusy = false;
        m_chats.clear();
        m_users.clear();
        m_files.clear();
        m_wanted.clear();
        m_myId = 0;
        m_chatsLoaded = false;
        m_callbacks.clear();
        setBusy(false);
        setAuth(u"off"_s);
        recountUnread();
        start();
    }
}

void TelegramClient::loginStep(const QJsonObject &request)
{
    if (m_busy)
        return;
    setError({});
    setBusy(true);
    send(request, [this](const QJsonObject &r) {
        setBusy(false);
        if (type(r) == "error"_L1)
            setError(str(r, "message"_L1));
    });
}

void TelegramClient::setPhone(const QString &phone)
{
    loginStep(QJsonObject{{"@type"_L1, u"setAuthenticationPhoneNumber"_s}, {"phone_number"_L1, phone.trimmed()}});
}

void TelegramClient::useQr()
{
    m_phoneLogin = false;
    loginStep(QJsonObject{{"@type"_L1, u"requestQrCodeAuthentication"_s}, {"other_user_ids"_L1, QJsonArray()}});
}

void TelegramClient::usePhone()
{
    m_phoneLogin = true;
    setError({});
    if (m_auth == "qr"_L1)
        logOut(); // TDLib takes no phone number while a QR code waits: start over
    else
        setAuth(u"phone"_s);
}

void TelegramClient::checkCode(const QString &code)
{
    loginStep(QJsonObject{{"@type"_L1, u"checkAuthenticationCode"_s}, {"code"_L1, code.trimmed()}});
}

void TelegramClient::checkPassword(const QString &password)
{
    loginStep(QJsonObject{{"@type"_L1, u"checkAuthenticationPassword"_s}, {"password"_L1, password}});
}

void TelegramClient::resendCode()
{
    send(QJsonObject{{"@type"_L1, u"resendAuthenticationCode"_s}}, [this](const QJsonObject &r) {
        if (type(r) == "error"_L1)
            setError(str(r, "message"_L1));
    });
}

void TelegramClient::restartLogin()
{
    // logging out of an unfinished login drops it and asks for a number again
    logOut();
}

void TelegramClient::logOut()
{
    send(QJsonObject{{"@type"_L1, u"logOut"_s}});
}

// --- methods
