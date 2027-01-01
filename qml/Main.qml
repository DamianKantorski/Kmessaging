import QtQuick
import QtQml.Models
import Kmessaging
import "Helpers.js" as H

// What runs whether a window is open or not: the connections' state, the
// unread counts, notifications and replies from them, the session the
// daemon is told about. The window itself (AppWindow.qml) comes and goes:
// Desktop.windowLoaded says when it should exist (made on demand, let go
// after a while in the tray, so its memory goes back to the system).
QtObject {
    id: app

    // the window while there is one
    property var window: null
    function syncWindow() {
        if (Desktop.windowLoaded && !window) {
            window = windowComponent.createObject(null, {app: app});
        } else if (!Desktop.windowLoaded && window) {
            const w = window;
            window = null;
            w.destroy();
        }
    }
    Component.onCompleted: syncWindow()
    property Component windowComponent: Component { AppWindow {} }
    readonly property bool focused: window !== null && window.inFront && window.visible
    readonly property bool shown: window !== null && window.visible
    // kept across windows
    property rect windowGeometry: Qt.rect(0, 0, 0, 0)
    property bool windowMaximized: false

    // chat id -> TypingRow, for the list and the chat header, every service
    property var tgTyping: ({})
    // networks through kmessaging-bridged: network -> {chat id: TypingRow}
    property var bridgeTyping: ({})
    readonly property var typing: {
        const t = Object.assign({}, tgTyping, ...Object.keys(bridgeTyping).map(k => bridgeTyping[k]));
        return LinkedChats.groups.length > 0 ? Object.assign(t, LinkedChats.typingIn(t)) : t;
    }

    readonly property int bridgeUnread: Bridges.names.reduce((n, name) => n + Bridges.client(name).unread, 0)
    onBridgeUnreadChanged: updateUnread()
    function updateUnread() {
        Desktop.unread = Telegram.unread + bridgeUnread + SessionNet.unread;
    }

    // a service's chat list (the View), for the forward dialog
    function chatsFor(service) {
        if (service === "telegram")
            return tgChats;
        if (service === "session")
            return sessionChats;
        if (service === "linked")
            return linkedChats;
        return bridgeChats[Bridges.names.indexOf(service)] || null;
    }

    // each bridged network's chat list, typing and notifications
    property var bridgeChats: []
    property Instantiator bridgeFeeds: Instantiator {
        model: Bridges.names
        delegate: QtObject {
            id: feeds
            required property string modelData
            readonly property var client: Bridges.client(modelData)
            property View chats: View {
                service: feeds.modelData
                view: "chats"
                params: ({filter: "CHAT_FILTER_ALL"})
                limit: 500
                enabled: feeds.client.ready
            }
            property View typing: TypingFeed {
                service: feeds.modelData
                enabled: feeds.client.ready
                onUpdated: {
                    const t = Object.assign({}, app.bridgeTyping);
                    t[feeds.modelData] = rows();
                    app.bridgeTyping = t;
                }
            }
            property View notifications: NotificationFeed {
                service: feeds.modelData
                enabled: feeds.client.ready
            }
        }
        onObjectAdded: (index, object) => {
            const a = app.bridgeChats.slice();
            a[index] = object.chats;
            app.bridgeChats = a;
        }
    }

    // what a click on a chat's notification opens: the linked chat it is in,
    // or the chat itself (Settings.notificationsToLinked)
    function behindNotification(chatId) {
        const group = Settings.notificationsToLinked ? LinkedChats.groups.find(g => g.members.some(m => m.chat === chatId)) : null;
        return group ? group.id : chatId;
    }
    function openChat(chatId) {
        if (!chatId)
            return;
        Desktop.raise();
        Workspace.openChat(chatId);
        if (window)
            window.chatWanted = true;
    }
    function showError(text) {
        if (window)
            window.showError(text);
        else
            console.warn(text);
    }

    // a chat in the current tab, by itself or in a linked one
    function isShown(chatId) {
        // (on a phone the list may be in front of it)
        if (Desktop.phone && !(window && window.chatShown))
            return false;
        return Workspace.isShown(chatId)
            || LinkedChats.groups.some(g => Workspace.isShown(g.id) && g.members.some(m => m.chat === chatId));
    }

    // the app in front or not, and the chat on show: WhatsApp shows us online
    // meanwhile, and then tells us who else is and who's typing; Messenger's
    // encrypted chats the same, while one of them is on show
    readonly property bool bridgeUp: Bridges.names.some(n => Bridges.client(n).ready)
    // (of a linked one: the network an answer goes to)
    function shownChat(id) {
        return Messenger.serviceOf(id) === "linked" ? LinkedChats.targetOf(id) : id;
    }
    function sendSession() {
        if (bridgeUp)
            Messenger.callOn(Bridges.names[0], "session_update",
                             {focused: app.focused, active_chat_id: app.focused && (!Desktop.phone || window.chatShown) ? shownChat(Workspace.focusChat) : ""});
    }
    onFocusedChanged: sendSession()
    onBridgeUpChanged: sendSession()
    property Connections sessionFocus: Connections {
        target: Workspace
        function onFocusChatChanged() { app.sendSession() }
    }

    // Marks a chat read up to upTo, or up to its newest message when upTo is
    // not a full message id ("<chat address>/<id>"): the daemon takes nothing
    // less, so the newest one is looked up through a one-row messages view.
    function markChatRead(chatId, upTo) {
        if (upTo && upTo.indexOf("/") > 0) {
            Messenger.call("chat_mark_read", {chat_id: chatId, up_to_message_id: upTo});
            return;
        }
        newestLookup.createObject(app, {chatId: chatId});
    }

    // answers from notifications: on a phone the app may have been started by
    // one, and its network is not ready yet
    property var replies: []
    function serviceReady(name) {
        return name === "telegram" ? Telegram.ready : name === "session" ? SessionNet.ready
             : Bridges.names.indexOf(name) >= 0 && Bridges.client(name).ready;
    }
    function sendReplies() {
        const wait = [];
        for (const r of replies) {
            if (serviceReady(Messenger.serviceOf(r.chat)))
                // then read up to the chat's newest message as it is stored
                Messenger.call("send_text", {chat_id: r.chat, text: r.text, key: Messenger.newKey()},
                               () => app.markChatRead(r.chat, r.message));
            else if (Date.now() < r.until)
                wait.push(r);
        }
        replies = wait;
    }
    property Timer repliesWait: Timer {
        interval: 1000
        repeat: true
        running: app.replies.length > 0
        onTriggered: app.sendReplies()
    }

    // QtObject has no default property: everything below hangs off this list
    property list<QtObject> parts: [
        Connections {
            target: Telegram
            function onUnreadChanged() { app.updateUnread() }
            // logged out: its tabs and drafts go with the account
            function onAuthStateChanged() {
                if (Telegram.authState === "phone" || Telegram.authState === "qr")
                    Workspace.resetService("telegram");
            }
        },
        Connections {
            target: Desktop
            function onWindowLoadedChanged() { app.syncWindow() }
            function onNotificationActivated(chatId) { app.openChat(app.behindNotification(chatId)) }
            function onNotificationReplied(chatId, messageId, text) {
                app.replies.push({chat: chatId, message: messageId, text: text, until: Date.now() + 10 * 60000});
                app.sendReplies();
            }
            function onQuitRequested() { Qt.quit() }
        },

        View {
            id: tgChats
            service: "telegram"
            view: "chats"
            params: ({filter: "CHAT_FILTER_ALL"})
            limit: 500
            enabled: Telegram.ready
        },

        TypingFeed {
            service: "telegram"
            enabled: Telegram.ready
            onUpdated: app.tgTyping = rows()
        },

        NotificationFeed {
            service: "telegram"
            enabled: Telegram.ready
        },

        // Session: libsession in the app
        Connections {
            target: SessionNet
            function onUnreadChanged() { app.updateUnread() }
            // logged out: its tabs and drafts go with the account
            function onReadyChanged() {
                if (!SessionNet.ready)
                    Workspace.resetService("session");
            }
        },
        View {
            id: sessionChats
            service: "session"
            view: "chats"
            params: ({filter: "CHAT_FILTER_ALL"})
            limit: 500
            enabled: SessionNet.ready
        },
        NotificationFeed {
            service: "session"
            enabled: SessionNet.ready
        },

        // chats linked across networks (their messages are counted and
        // announced by the networks themselves)
        View {
            id: linkedChats
            service: "linked"
            view: "chats"
            params: ({filter: "CHAT_FILTER_ALL"})
            limit: 500
        },

        // the disk limit from the settings, kept by Storage
        Binding {
            target: Storage
            property: "limitMb"
            value: Settings.cacheLimitMb
        }
    ]
    readonly property View sessionChatsView: sessionChats
    readonly property View linkedChatsView: linkedChats
    // Telegram's chat list, for the window's pane
    readonly property View tgChatsView: tgChats

    component TypingFeed: View {
        view: "typing"
        function rows() {
            const t = {};
            for (let i = 0; i < count; ++i) {
                const r = get(i);
                t[r.chat_id] = r;
            }
            return t;
        }
    }

    // the daemon (or the Telegram client) decides what deserves a popup; we
    // draw it with KNotification
    component NotificationFeed: View {
        id: feed
        property var shown: ({})
        view: "notifications"
        function show(id, item) {
            if (!ready || shown[id] === item.message_id)
                return;
            if (app.focused && app.isShown(item.chat_id))
                return;
            shown[id] = item.message_id;
            Desktop.notify(item, service);
        }
        onRowInserted: (id, item) => show(id, item)
        onRowUpdated: (id, item) => show(id, item)
        onRowRemoved: id => {
            delete shown[id];
            Desktop.closeNotification(id);
        }
        onReadyChanged: {
            // what was pending before we came up is not news; remember it quietly
            if (!ready)
                return;
            for (let i = 0; i < count; ++i) {
                const r = get(i);
                shown[r.id] = r.message_id;
            }
        }
    }

    property Component newestLookup: Component {
        View {
            id: lookup
            property string chatId
            view: "messages"
            params: ({chat_id: chatId, latest: {}})
            // a few: the newest may be our own reply, not stored yet
            limit: 5
            descending: true
            onCountChanged: {
                const newest = H.newestStored(lookup);
                if (newest) {
                    Messenger.call("chat_mark_read", {chat_id: chatId, up_to_message_id: newest.id});
                    lookup.destroy();
                }
            }
            onFailed: lookup.destroy()
            // an empty chat never fills: don't keep the subscription around
            property Timer giveUp: Timer { running: true; interval: 15000; onTriggered: lookup.destroy() }
        }
    }
}
