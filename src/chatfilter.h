// Which chats a list shows (the filter menu of ChatListPane.qml).
#pragma once

#include "whatevr/v2/chats.pb.h"

#include <QString>

inline bool chatPasses(const QString &filter, const whatevr::v2::ChatRow &row)
{
    if (filter == QLatin1String("CHAT_FILTER_DIRECT"))
        return row.type() == whatevr::v2::CHAT_TYPE_DIRECT;
    if (filter == QLatin1String("CHAT_FILTER_GROUPS"))
        return row.type() != whatevr::v2::CHAT_TYPE_DIRECT;
    if (filter == QLatin1String("CHAT_FILTER_BLOCKED"))
        return row.blocked();
    return true;
}
