// The services with libraries of their own (TDLib, libsession), and the chats
// linked across networks, are not in these tests: there are none of them.
#include "linked/linkedchats.h"
#include "session/session.h"
#include "telegram/telegram.h"

TelegramClient *TelegramClient::instance() { return nullptr; }
SessionClient *SessionClient::instance() { return nullptr; }
LinkedChats *LinkedChats::instance() { return nullptr; }
bool SessionClient::can(const QString &) const { return false; }
