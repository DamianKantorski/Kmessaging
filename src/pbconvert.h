// Generic conversion between protobuf messages and QVariant trees, so QML
// can read every row the daemon sends and build every request by name.
#pragma once

#include <QString>
#include <QVariant>

#include <string_view>

namespace google::protobuf {
class Message;
}

namespace pb {

// protobuf strings (std::string or string_view, by edition) to QString
inline QString qstr(std::string_view s)
{
    return QString::fromUtf8(s.data(), qsizetype(s.size()));
}

// Message -> QVariantMap.
//  - scalars and strings are always present (implicit presence defaults)
//  - singular submessages only when set (so QML can test `x.reply_to`)
//  - oneof arms only when set, plus "<oneof>_case" naming the arm ("" if none)
//  - enums as their value name ("MESSAGE_STATUS_READ"); unknown as number
//  - bytes as QByteArray, except fields named "waveform" -> list of ints
QVariantMap toVariant(const google::protobuf::Message &msg);

// QVariantMap -> Message. Keys are field names; enums take a name or number;
// nested messages take maps; repeated fields take lists. Returns false and
// sets *error on an unknown field or a type mismatch.
bool fromVariant(const QVariantMap &map, google::protobuf::Message *msg, QString *error);

} // namespace pb
