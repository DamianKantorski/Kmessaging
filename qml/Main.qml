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
    readonly property bool focused: window !== null && window.active && window.visible
    readonly property bool shown: window !== null && window.visible
    // kept across windows
    property rect windowGeometry: Qt.rect(0, 0, 0, 0)
    property bool windowMaximized: false

    readonly property var connection: connectionView.object
    readonly property bool loggedIn: Client.connected && connection.state !== undefined
                                     && connection.state !== "CONNECTION_STATE_NEED_LOGIN"
                                     && connection.state !== "CONNECTION_STATE_STARTING"
    // chat id -> TypingRow, for the list and the chat header, both services
    property var waTyping: ({})
    property var tgTyping: ({})
    // networks through kmessaging-bridged: network -> {chat id: TypingRow}
    property var bridgeTyping: ({})
    readonly property var typing: Object.assign({}, waTyping, tgTyping,
                                                ...Object.keys(bridgeTyping).map(k => bridgeTyping[k]))

    property int waUnread: 0
    readonly property int bridgeUnread: Bridges.names.reduce((n, name) => n + Bridges.client(name).unread, 0)
    onBridgeUnreadChanged: updateUnread()
    function updateUnread() {
        waUnread = waChats.enabled ? waChats.unreadTotal() : 0;
        Desktop.unread = waUnread + Telegram.unread + bridgeUnread;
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

    function openChat(chatId) {
        if (!chatId)
            return;
        Desktop.raise();
        Workspace.openChat(chatId);
    }
    function showError(text) {
        if (window)
            window.showError(text);
        else
            console.warn(text);
    }

    function sendSession() {
        if (!Client.connected)
            return;
        Client.call("session_update", {
            focused: app.focused,
            active_chat_id: app.shown ? Workspace.focusChat : "",
            shows_notifications: true
        });
    }
    onFocusedChanged: sendSession()
    onShownChanged: sendSession()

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
            target: Workspace
            function onFocusChatChanged() { app.sendSession() }
        },
        Connections {
            target: Client
            function onConnectedChanged() { app.sendSession() }
            function onOpenChatRequested(chatId) { app.openChat(chatId) }
            function onActivateRequested() { Desktop.raise() }
            function onRequestFailed(method, error) {
                // background chores: nothing for the user to act on
                if (method === "session_update" || method === "chat_typing" || method === "chat_mark_read") {
                    console.warn(method, error.message);
                    return;
                }
                // these say it themselves, in words of their own
                if (method === "send_cancel")
                    return;
                app.showError(qsTr("Error (%1): %2").arg(method).arg(error.message));
            }
        },
        Connections {
            target: Desktop
            function onWindowLoadedChanged() { app.syncWindow() }
            function onNotificationActivated(chatId) { app.openChat(chatId) }
            function onNotificationReplied(chatId, messageId, text) {
                // then read up to the chat's newest message as the daemon has
                // stored it. Neither id at hand works: the notification's is the
                // bare WhatsApp id (whatevrd 0.9.1), and the reply's own is not
                // stored until WhatsApp's server acks it ("no message ...").
                Messenger.call("send_text", {chat_id: chatId, text: text, key: Messenger.newKey()},
                            () => app.markChatRead(chatId, messageId));
            }
            function onQuitRequested() { Qt.quit() }
        },

        View {
            id: connectionView
            view: "connection"
            // logged out (or another account about to log in): drop every tab
            // and draft of the old one
            onObjectChanged: if (object.state === "CONNECTION_STATE_NEED_LOGIN") Workspace.resetService("whatsapp")
        },
        View {
            id: waChats
            view: "chats"
            params: ({filter: "CHAT_FILTER_ALL"})
            limit: 500
            enabled: app.loggedIn
            onUpdated: app.updateUnread()
            onEnabledChanged: app.updateUnread()
            onReplaced: (oldId, newId) => {
                Workspace.replaceChat(oldId, newId);
            }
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
            enabled: app.loggedIn
            onUpdated: app.waTyping = rows()
        },
        TypingFeed {
            service: "telegram"
            enabled: Telegram.ready
            onUpdated: app.tgTyping = rows()
        },

        NotificationFeed {
            enabled: app.loggedIn
        },
        NotificationFeed {
            service: "telegram"
            enabled: Telegram.ready
        }
    ]
    // the chat lists, for the window's panes
    readonly property View chatsView: waChats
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
            if (app.focused && Workspace.isShown(item.chat_id))
                return;
            shown[id] = item.message_id;
            Desktop.notify(item);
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
