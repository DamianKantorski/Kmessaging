// What the Session sources share with each other, and nothing else does:
// libsession's headers, SessionClient's private state (Impl) and the small
// conversions between libsession's types and the app's.
#pragma once

// libsession's headers first: Qt's keyword macros (emit, signals) must not
// meet them
#include <session/client.hpp>
#include <session/logging.hpp>
#include <session/network/network_opt.hpp>
#include <session/network/session_network.hpp>

#include "session.h"

#include "view.h"
#include "whatevr/v2/frame.pb.h"

#include <QLoggingCategory>
#include <QSet>
#include <QString>
#include <QVariantMap>

#include <map>
#include <memory>

Q_DECLARE_LOGGING_CATEGORY(lcSession)
Q_DECLARE_LOGGING_CATEGORY(lcSessionLib)

namespace v2 = whatevr::v2;
namespace sc = session::client;

namespace sess {

using namespace Qt::StringLiterals;

// ---------------------------------------------------------------- strings

inline std::string sd(const QString &q)
{
    const QByteArray b = q.toUtf8();
    return std::string(b.constData(), size_t(b.size()));
}

inline QString qs(std::string_view s)
{
    return QString::fromUtf8(s.data(), qsizetype(s.size()));
}

template <size_t N>
QString hex(const std::array<std::byte, N> &b)
{
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(b.data()), qsizetype(N)).toHex());
}

template <size_t N>
QString hex(std::span<const std::byte, N> b)
{
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(b.data()), qsizetype(b.size())).toHex());
}

// a view's sort key: big-endian, so bytes compare as numbers
inline std::string be64(quint64 v)
{
    std::string s(8, '\0');
    for (int i = 7; i >= 0; --i, v >>= 8)
        s[size_t(i)] = char(v & 0xff);
    return s;
}

inline qint64 msOf(session::sys_ms t)
{
    return qint64(t.time_since_epoch().count());
}

// ---------------------------------------------------------------- ids

// a conversation as the app knows it: "se:<its id string>"
inline QString chatKey(const QString &convo)
{
    return u"se:"_s + convo;
}

// a message: "se:<conversation>/<message's local id>"
inline QString messageKey(const QString &convo, qint64 message)
{
    return chatKey(convo) + u'/' + QString::number(message);
}

inline QString messageKey(const sc::Message &m)
{
    return messageKey(qs(m.conversation.to_string()), m.id);
}

// "se:<convo>" or "se:<convo>/<message>": the conversation's id string
inline QString convoOf(const QString &id)
{
    if (!id.startsWith("se:"_L1))
        return {};
    const qsizetype slash = id.indexOf(u'/', 3);
    return slash < 0 ? id.mid(3) : id.mid(3, slash - 3);
}

// the message's local id, or -1 ("se:<convo>/<message>", and an album
// item's "se:<convo>/<message>#<index>")
inline qint64 messageOf(const QString &id)
{
    const qsizetype slash = id.lastIndexOf(u'/');
    if (!id.startsWith("se:"_L1) || slash < 0)
        return -1;
    const qsizetype hash = id.indexOf(u'#', slash);
    bool ok = false;
    const qint64 n = id.mid(slash + 1, hash < 0 ? -1 : hash - slash - 1).toLongLong(&ok);
    return ok ? n : -1;
}

// which of a message's files an album item is (0 for a message itself)
inline int attachmentOf(const QString &id)
{
    const qsizetype hash = id.lastIndexOf(u'#');
    return hash < 0 ? 0 : id.mid(hash + 1).toInt();
}

// "05ab12…ef34" for an account with no name yet
inline QString shortId(const QString &hex)
{
    return hex.size() > 12 ? hex.left(6) + u'…' + hex.right(4) : hex;
}

// a message's place in its view: time, then id
inline std::string sortKey(const sc::Message &m)
{
    return be64(quint64(msOf(m.timestamp))) + be64(quint64(m.id));
}

// ---------------------------------------------------------------- errors

inline QVariantMap errorMap(const QString &message, const QString &code = u"ERROR_CODE_INTERNAL"_s)
{
    return {{u"code"_s, code}, {u"message"_s, message}};
}

inline QString errorText(const session::Error &e)
{
    return qs(e.message);
}

// a Reply for libsession's "done, or why not"
inline auto answer(const SessionClient::Reply &reply)
{
    return [reply](session::Expected<void> r) {
        if (reply)
            reply({}, r ? QVariantMap() : errorMap(errorText(r.error())));
    };
}

// the same, for the operations that answer whether they did anything
inline auto answerBool(const SessionClient::Reply &reply)
{
    return [reply](session::Expected<bool> r) {
        if (reply)
            reply({}, r ? QVariantMap() : errorMap(errorText(r.error())));
    };
}

// a conversation that is muted, for now or for good
inline bool isMuted(const sc::AnyConversation &c)
{
    return c.mute_until() > std::chrono::system_clock::now()
        || c.notifications() == session::config::notify_mode::disabled;
}

// ---------------------------------------------------------------- files

// what a file is: its content type, or, when the sender gave none (or only
// "application/octet-stream", as Session for iOS does for a pasted
// picture), what the downloaded file or its name says it is
QString attachmentMime(const sc::Attachment &a, const QString &path);
// whether a file is drawn in the bubble as a picture (any image Qt reads,
// not only the ones libsession calls gallery_viewable)
bool shownAsPicture(const QString &mime);
// whether a message's first file is fetched without a click: a picture (or
// what may be one) not too big
bool fetchedItself(const sc::Message &m, size_t index, const QString &path);
// a HEIF picture (HEIC from an iPhone, AVIF) Qt cannot read but libvips
// can: shown through a JPEG copy beside it (displayCopyPath)
bool needsDisplayCopy(const QString &mime);
QString displayCopyPath(const QString &path);

} // namespace sess

struct SessionClient::Impl {
    std::unique_ptr<sc::Client> client;
    // the conversation list and the message requests, by id string
    std::map<QString, sc::AnyConversation> convos;
    // downloads under way, by "<message>/<index>"
    QSet<QString> fetching;
    QHash<qint64, QSet<qint64>> answers; // a message whose file is on its way -> those that quote it
    // files whose JPEG copy is being made
    QSet<QString> converting;
    // profile pictures asked for (or given up on), by their file
    QSet<QString> pictures;
    QString filesDir;

    sc::AnyConversation *convo(const QString &id)
    {
        const auto it = convos.find(id);
        return it == convos.end() ? nullptr : &it->second;
    }
    const sc::AnyConversation *convo(const QString &id) const
    {
        const auto it = convos.find(id);
        return it == convos.end() ? nullptr : &it->second;
    }

    QString convoName(const QString &id) const;
    // where an attachment is kept once fetched
    QString filePath(qint64 message, const sc::Attachment &a) const;
    // a picture's file: the conversation, and its url (a new picture, a new file)
    QString picturePath(const QString &convo, const std::string &url) const;
};
