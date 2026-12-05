// Private to the Telegram client: what its source files share (helpers
// over TDLib's JSON). The class itself is split by topic across
// telegram.cpp (TDLib client, updates), telegram_auth.cpp, telegram_chats.cpp,
// telegram_messages.cpp, telegram_files.cpp, telegram_views.cpp and
// telegram_methods.cpp (what QML calls, a table of handlers).
#pragma once

#include "telegram.h"

#include "pbconvert.h"
#include "view.h"
#include "whatevr/v2/frame.pb.h"
#include <td/telegram/td_json_client.h>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QLoggingCategory>
#include <QMimeDatabase>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QRegularExpression>
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <limits>

Q_DECLARE_LOGGING_CATEGORY(lcTg)

namespace v2 = whatevr::v2;
using namespace Qt::StringLiterals;

// the key Telegram gives each app at my.telegram.org: built in with
// -DKMESSAGING_TG_API_ID=... -DKMESSAGING_TG_API_HASH=..., or set at run time
// (environment, or the login page into the settings)
#ifndef KMESSAGING_TG_API_ID
#define KMESSAGING_TG_API_ID 0
#endif
#ifndef KMESSAGING_TG_API_HASH
#define KMESSAGING_TG_API_HASH ""
#endif

namespace tg {

constexpr qint64 kTypingMs = 6000;

inline QString type(const QJsonObject &o)
{
    return o.value("@type"_L1).toString();
}

inline QJsonObject obj(const QJsonObject &o, QLatin1StringView key)
{
    return o.value(key).toObject();
}

inline QString str(const QJsonObject &o, QLatin1StringView key)
{
    return o.value(key).toString();
}

// TDLib sends int53 as numbers and int64 as strings
inline qint64 num(const QJsonValue &v)
{
    if (v.isString())
        return v.toString().toLongLong();
    return v.toInteger();
}

inline qint64 num(const QJsonObject &o, QLatin1StringView key)
{
    return num(o.value(key));
}

inline std::string sd(const QString &q)
{
    return q.toStdString();
}

// bytes that compare (memcmp) in the order of v
inline std::string be64(quint64 v)
{
    std::string b(8, '\0');
    for (int i = 0; i < 8; ++i)
        b[size_t(i)] = char((v >> (56 - 8 * i)) & 0xff);
    return b;
}

inline QString chatKey(qint64 chat)
{
    return u"tg:"_s + QString::number(chat);
}

inline QString messageKey(qint64 chat, qint64 msg)
{
    return u"tg:%1/%2"_s.arg(chat).arg(msg);
}

// a chat list by key: "chatListMain", "chatListArchive" or
// "chatListFolder:<id>"
inline QJsonObject listObject(const QString &list)
{
    if (list.startsWith("chatListFolder:"_L1))
        return QJsonObject{{"@type"_L1, u"chatListFolder"_s}, {"chat_folder_id"_L1, list.mid(15).toInt()}};
    return QJsonObject{{"@type"_L1, list}};
}

inline QString listKey(const QJsonObject &list)
{
    const QString t = list.value("@type"_L1).toString();
    if (t == "chatListFolder"_L1)
        return t + u':' + QString::number(list.value("chat_folder_id"_L1).toInt());
    return t;
}

// the list a chats view shows
inline QString subList(const QVariantMap &params)
{
    if (params.value(u"archived"_s).toBool())
        return u"chatListArchive"_s;
    const int folder = params.value(u"folder"_s).toInt();
    return folder > 0 ? u"chatListFolder:%1"_s.arg(folder) : u"chatListMain"_s;
}

inline QVariantMap errorMap(const QJsonObject &e)
{
    return {{u"code"_s, u"ERROR_CODE_TELEGRAM_%1"_s.arg(e.value("code"_L1).toInt())},
            {u"message"_s, e.value("message"_L1).toString()}};
}

inline QVariantMap errorMap(const QString &message)
{
    return {{u"code"_s, u"ERROR_CODE_INVALID_ARGUMENT"_s}, {u"message"_s, message}};
}

// Telegram's voice waveform: 5-bit samples, packed little-endian; the
// bubble draws 64 bars of 0..100
inline QByteArray waveform(const QString &b64)
{
    const QByteArray packed = QByteArray::fromBase64(b64.toLatin1());
    const int n = int(packed.size() * 8 / 5);
    if (n <= 0)
        return {};
    QList<int> samples;
    samples.reserve(n);
    for (int i = 0; i < n; ++i) {
        const int bit = i * 5;
        const int byte = bit / 8;
        int v = quint8(packed[byte]);
        if (byte + 1 < packed.size())
            v |= quint8(packed[byte + 1]) << 8;
        samples << ((v >> (bit % 8)) & 31);
    }
    QByteArray out(64, '\0');
    for (int i = 0; i < 64; ++i) {
        const int from = i * n / 64;
        const int to = std::max(from + 1, (i + 1) * n / 64);
        int peak = 0;
        for (int j = from; j < to && j < n; ++j)
            peak = std::max(peak, samples.at(j));
        out[i] = char(peak * 100 / 31);
    }
    return out;
}

// a message's content as one line (telegram_messages.cpp)
QString preview(const QJsonObject &content);

} // namespace tg

using namespace tg;
