#include "telegram_p.h"

void TelegramClient::sendParameters()
{
    if (!hasApiKey()) {
        setAuth(u"api"_s);
        return;
    }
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
        {"database_encryption_key"_L1, QString()},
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
    send(p, [this](const QJsonObject &r) {
        if (type(r) == "error"_L1) {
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
    } else if (t == "authorizationStateLoggingOut"_L1 || t == "authorizationStateClosing"_L1) {
        setAuth(u"closing"_s);
    } else if (t == "authorizationStateClosed"_L1) {
        // logged out (here or from another device): start over, empty
        m_client = 0;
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
