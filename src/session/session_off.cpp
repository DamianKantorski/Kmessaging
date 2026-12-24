// SessionClient in a build without libsession (KMESSAGING_SESSION off): it
// is there for QML all the same, never ready, with empty views.
#include "session.h"

#include "view.h"
#include "whatevr/v2/frame.pb.h"

#include <QStandardPaths>

namespace v2 = whatevr::v2;
using namespace Qt::StringLiterals;

struct SessionClient::Impl {
};

SessionClient::SessionClient(QObject *parent)
    : Service(parent)
    , d(std::make_unique<Impl>())
{
    s_self = this;
}

SessionClient::~SessionClient()
{
    if (s_self == this)
        s_self = nullptr;
}

void SessionClient::createAccount(const QString &) {}
void SessionClient::restoreAccount(const QString &) {}
QString SessionClient::recoveryPassword() { return {}; }
void SessionClient::setDisplayName(const QString &) {}
void SessionClient::logout() {}
void SessionClient::retryKey() {}
void SessionClient::startOver() {}
void SessionClient::migrate(bool) {}
void SessionClient::goBack() {}
dbcopies::Database SessionClient::database() const { return {}; }

void SessionClient::fullChats(Sub &sub)
{
    v2::ViewUpdate u;
    u.set_reset(true);
    u.mutable_ready()->set_exhausted(true);
    emitUpdate(sub, u);
}

void SessionClient::sendChat(Sub &) {}
void SessionClient::sendSelf(Sub &sub) { fullChats(sub); }
void SessionClient::fetchHistory(quint64, int, bool) {}

void SessionClient::runMethod(const QString &, const QVariantMap &, Reply reply)
{
    if (reply)
        reply({}, {{u"code"_s, u"ERROR_CODE_UNAVAILABLE"_s},
                   {u"message"_s, u"Kmessaging was built without Session"_s}});
}
