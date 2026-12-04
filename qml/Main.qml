import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging
import "Helpers.js" as H

Kirigami.ApplicationWindow {
    id: root

    // the list folds to avatars on request, or by itself when the window is
    // too narrow for both it and a chat
    readonly property bool sidebarFolded: Workspace.sidebarCollapsed
                                          || (width < Kirigami.Units.gridUnit * 42 && Workspace.count > 0)
    readonly property bool wide: width > Kirigami.Units.gridUnit * 40
    readonly property var connection: connectionView.object
    readonly property bool loggedIn: Client.connected && connection.state !== undefined
                                     && connection.state !== "CONNECTION_STATE_NEED_LOGIN"
                                     && connection.state !== "CONNECTION_STATE_STARTING"
    // chat id -> TypingRow, for the list and the chat header, both services
    property var waTyping: ({})
    property var tgTyping: ({})
    readonly property var typing: Object.assign({}, waTyping, tgTyping)
    readonly property bool onTelegram: Settings.currentService === "telegram"
    // the service on show needs a login (or isn't there at all)
    readonly property bool needsLogin: onTelegram ? !Telegram.ready : !root.loggedIn

    property int waUnread: 0
    function updateUnread() {
        waUnread = chatsView.enabled ? chatsView.unreadTotal() : 0;
        Desktop.unread = waUnread + Telegram.unread;
    }
    Connections {
        target: Telegram
        function onUnreadChanged() { root.updateUnread() }
        // logged out: its tabs and drafts go with the account
        function onAuthStateChanged() {
            if (Telegram.authState === "phone" || Telegram.authState === "qr")
                Workspace.resetService("telegram");
        }
    }

    title: "Kmessaging"
    width: Kirigami.Units.gridUnit * 64
    height: Kirigami.Units.gridUnit * 44
    minimumWidth: Kirigami.Units.gridUnit * 20
    minimumHeight: Kirigami.Units.gridUnit * 20
    visible: !startHidden

    pageStack.globalToolBar.style: Kirigami.ApplicationHeaderStyle.None
    pageStack.initialPage: Kirigami.Page {
        padding: 0
        globalToolBarStyle: Kirigami.ApplicationHeaderStyle.None

        // the window's zoom: the whole layout is laid out at 1/scale of the
        // window and scaled back up, so everything grows together
        Item {
            id: zoomed
            width: parent.width / Settings.uiScale
            height: parent.height / Settings.uiScale
            scale: Settings.uiScale
            transformOrigin: Item.TopLeft

        RowLayout {
            anchors.fill: parent
            spacing: 0

            // the services, one above the other; each has its own list
            ServiceRail {
                Layout.fillHeight: true
                whatsappUnread: root.waUnread
                telegramUnread: Telegram.unread
                whatsappReady: root.loggedIn
                telegramReady: Telegram.ready
            }
            Kirigami.Separator {
                Layout.fillHeight: true
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                RowLayout {
                    anchors.fill: parent
                    spacing: 0

                    StackLayout {
                        currentIndex: root.onTelegram ? 1 : 0
                        Layout.fillHeight: true
                        Layout.fillWidth: false
                        Layout.preferredWidth: root.sidebarFolded
                                               ? Kirigami.Units.iconSizes.large + Kirigami.Units.largeSpacing * 3
                                               : Kirigami.Units.gridUnit * 21
                        Behavior on Layout.preferredWidth {
                            NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.InOutQuad }
                        }
                        ChatListPane {
                            service: "whatsapp"
                            title: "WhatsApp"
                            chats: chatsView
                            collapsed: root.sidebarFolded
                        }
                        ChatListPane {
                            service: "telegram"
                            title: "Telegram"
                            chats: tgChatsView
                            collapsed: root.sidebarFolded
                        }
                    }
                    Kirigami.Separator {
                        Layout.fillHeight: true
                    }
                    WorkspaceView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                    }
                }

                // whatever stands between the user and this service's chats
                Loader {
                    anchors.fill: parent
                    z: 1000
                    active: root.needsLogin
                    sourceComponent: root.onTelegram ? telegramLogin : whatsappLogin
                }
            }
        }
        }

    }

    function openChat(chatId) {
        if (!chatId)
            return;
        Desktop.raise();
        Workspace.openChat(chatId);
    }

    // keyboard: tabs like a browser
    Shortcut { sequence: "Ctrl+W"; onActivated: Workspace.closeCurrent() }
    Shortcut { sequences: ["Ctrl+Tab", "Ctrl+PgDown"]; onActivated: Workspace.nextTab() }
    Shortcut { sequences: ["Ctrl+Shift+Tab", "Ctrl+PgUp"]; onActivated: Workspace.previousTab() }
    Shortcut { sequence: "Ctrl+B"; onActivated: Workspace.sidebarCollapsed = !Workspace.sidebarCollapsed }
    Shortcut { sequences: ["Ctrl++", "Ctrl+="]; onActivated: Settings.zoomIn() }
    Shortcut { sequence: "Ctrl+-"; onActivated: Settings.zoomOut() }
    Shortcut { sequence: "Ctrl+0"; onActivated: Settings.zoomReset() }
    Shortcut { sequences: [StandardKey.Preferences, "Ctrl+,"]; onActivated: root.openSettings() }

    function openSettings() {
        settingsLoader.active = true;
        settingsLoader.item.open();
    }
    // made on first use, kept after
    Loader {
        id: settingsLoader
        active: false
        sourceComponent: SettingsDialog {}
    }
    Instantiator {
        model: 9
        delegate: Shortcut {
            required property int index
            sequence: "Ctrl+" + (index + 1)
            onActivated: Workspace.activateTab(index === 8 ? Workspace.count - 1 : index)
        }
    }
    Connections {
        target: Workspace
        function onGroupFull() {
            root.showError(qsTr("A tab holds at most %n chat(s)", "", Workspace.maxPerTab));
        }
    }

    Connections {
        target: Outbox
        function onFailed(chatId, message) { root.showError(message) }
    }

    function showError(text) {
        showPassiveNotification(text, "long");
    }

    function sendSession() {
        if (!Client.connected)
            return;
        Client.call("session_update", {
            focused: root.active && root.visible,
            active_chat_id: root.visible ? Workspace.focusChat : "",
            shows_notifications: true
        });
    }

    onActiveChanged: sendSession()
    onVisibleChanged: sendSession()
    Connections {
        target: Workspace
        function onFocusChatChanged() { root.sendSession() }
    }

    onClosing: close => {
        if (Desktop.trayAvailable) {
            close.accepted = false;
            root.hide();
        }
    }

    Component.onCompleted: Desktop.window = root

    Connections {
        target: Client
        function onConnectedChanged() { root.sendSession() }
        function onOpenChatRequested(chatId) { root.openChat(chatId) }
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
            root.showError(qsTr("Error (%1): %2").arg(method).arg(error.message));
        }
    }

    Connections {
        target: Desktop
        function onNotificationActivated(chatId) { root.openChat(chatId) }
        function onNotificationReplied(chatId, messageId, text) {
            // then read up to the chat's newest message as the daemon has
            // stored it. Neither id at hand works: the notification's is the
            // bare WhatsApp id (whatevrd 0.9.1), and the reply's own is not
            // stored until WhatsApp's server acks it ("no message ...").
            Messenger.call("send_text", {chat_id: chatId, text: text, key: Messenger.newKey()},
                        () => root.markChatRead(chatId, messageId));
        }
        function onQuitRequested() { Qt.quit() }
    }

    // Marks a chat read up to upTo, or up to its newest message when upTo is
    // not a full message id ("<chat address>/<id>"): the daemon takes nothing
    // less, so the newest one is looked up through a one-row messages view.
    function markChatRead(chatId, upTo) {
        if (upTo && upTo.indexOf("/") > 0) {
            Messenger.call("chat_mark_read", {chat_id: chatId, up_to_message_id: upTo});
            return;
        }
        newestLookup.createObject(root, {chatId: chatId});
    }

    Component {
        id: newestLookup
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

    View {
        id: connectionView
        view: "connection"
        // logged out (or another account about to log in): drop every tab
        // and draft of the old one
        onObjectChanged: if (object.state === "CONNECTION_STATE_NEED_LOGIN") Workspace.resetService("whatsapp")
    }

    View {
        id: chatsView
        view: "chats"
        params: ({filter: "CHAT_FILTER_ALL"})
        limit: 500
        enabled: root.loggedIn
        onUpdated: root.updateUnread()
        onEnabledChanged: root.updateUnread()
        onReplaced: (oldId, newId) => {
            Workspace.replaceChat(oldId, newId);
        }
    }

    View {
        id: tgChatsView
        service: "telegram"
        view: "chats"
        params: ({filter: "CHAT_FILTER_ALL"})
        limit: 500
        enabled: Telegram.ready
    }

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
    TypingFeed {
        enabled: root.loggedIn
        onUpdated: root.waTyping = rows()
    }
    TypingFeed {
        service: "telegram"
        enabled: Telegram.ready
        onUpdated: root.tgTyping = rows()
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
            if (root.active && root.visible && Workspace.isShown(item.chat_id))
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
    NotificationFeed {
        enabled: root.loggedIn
    }
    NotificationFeed {
        service: "telegram"
        enabled: Telegram.ready
    }

    Component {
        id: whatsappLogin
        Rectangle {
            color: Kirigami.Theme.backgroundColor
            Kirigami.Theme.colorSet: Kirigami.Theme.Window
            Kirigami.Theme.inherit: false

            Loader {
                anchors.fill: parent
                active: Client.connected && root.connection.state === "CONNECTION_STATE_NEED_LOGIN"
                sourceComponent: LoginPage {}
            }

            Kirigami.PlaceholderMessage {
                anchors.centerIn: parent
                width: parent.width - Kirigami.Units.gridUnit * 4
                visible: !Client.connected || root.connection.state === undefined
                         || root.connection.state === "CONNECTION_STATE_STARTING"
                icon.name: Client.connected ? "network-connect" : "network-disconnect"
                text: Client.connected ? qsTr("Starting whatevrd…") : qsTr("Not connected to whatevrd")
                explanation: Client.connected ? "" :
                    qsTr("Start the daemon with:\nsystemctl --user enable --now whatevrd.socket\n\nSocket: %1\n%2")
                        .arg(Client.socketPath).arg(Client.lastError)
            }
        }
    }

    Component {
        id: telegramLogin
        Rectangle {
            color: Kirigami.Theme.backgroundColor
            Kirigami.Theme.colorSet: Kirigami.Theme.Window
            Kirigami.Theme.inherit: false
            TelegramLoginPage {
                anchors.fill: parent
            }
        }
    }

    // a status line while whatsapp itself is unreachable
    footer: QQC2.ToolBar {
        visible: root.loggedIn && root.connection.state !== "CONNECTION_STATE_ONLINE"
        contentItem: RowLayout {
            QQC2.BusyIndicator {
                running: parent.visible && root.connection.state === "CONNECTION_STATE_CONNECTING"
                Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                Layout.preferredWidth: Layout.preferredHeight
            }
            QQC2.Label {
                Layout.fillWidth: true
                text: root.connection.detail || qsTr("Not connected to WhatsApp")
                elide: Text.ElideRight
            }
            QQC2.Button {
                visible: root.connection.can_reconnect === true
                text: qsTr("Reconnect")
                icon.name: "view-refresh"
                onClicked: Client.call("daemon_reconnect")
            }
        }
    }
}
