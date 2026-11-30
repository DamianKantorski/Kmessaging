import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import WhatevrKde

Kirigami.ApplicationWindow {
    id: root

    property string currentChatId: ""
    readonly property bool wide: width > Kirigami.Units.gridUnit * 40
    readonly property var connection: connectionView.object
    readonly property bool loggedIn: Client.connected && connection.state !== undefined
                                     && connection.state !== "CONNECTION_STATE_NEED_LOGIN"
                                     && connection.state !== "CONNECTION_STATE_STARTING"
    // chat id -> TypingRow, for the list and the chat header
    property var typing: ({})

    title: "WhatsApp"
    width: Kirigami.Units.gridUnit * 64
    height: Kirigami.Units.gridUnit * 44
    minimumWidth: Kirigami.Units.gridUnit * 20
    minimumHeight: Kirigami.Units.gridUnit * 20
    visible: !startHidden

    pageStack.initialPage: chatListComponent
    pageStack.defaultColumnWidth: Kirigami.Units.gridUnit * 22
    pageStack.globalToolBar.style: Kirigami.ApplicationHeaderStyle.ToolBar
    pageStack.globalToolBar.showNavigationButtons: Kirigami.ApplicationHeaderStyle.ShowBackButton
    pageStack.columnView.columnResizeMode: wide ? Kirigami.ColumnView.FixedColumns : Kirigami.ColumnView.SingleColumn

    function openChat(chatId) {
        if (!chatId)
            return;
        Desktop.raise();
        if (currentChatId === chatId && pageStack.depth > 1) {
            pageStack.currentIndex = 1;
            return;
        }
        currentChatId = chatId;
        while (pageStack.depth > 1)
            pageStack.pop();
        pageStack.push(chatPageComponent, {chatId: chatId});
        Qt.callLater(() => {
            if (pageStack.currentItem && pageStack.currentItem.focusComposer)
                pageStack.currentItem.focusComposer();
        });
    }

    function closeChat() {
        currentChatId = "";
        while (pageStack.depth > 1)
            pageStack.pop();
    }

    function showError(text) {
        showPassiveNotification(text, "long");
    }

    function sendSession() {
        if (!Client.connected)
            return;
        Client.call("session_update", {
            focused: root.active && root.visible,
            active_chat_id: (root.visible && pageStack.depth > 1) ? currentChatId : "",
            shows_notifications: true
        });
    }

    onActiveChanged: sendSession()
    onVisibleChanged: sendSession()
    onCurrentChatIdChanged: sendSession()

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
            if (method === "session_update" || method === "chat_typing")
                return;
            root.showError(qsTr("Błąd (%1): %2").arg(method).arg(error.message));
        }
    }

    Connections {
        target: Desktop
        function onNotificationActivated(chatId) { root.openChat(chatId) }
        function onNotificationReplied(chatId, messageId, text) {
            Client.call("send_text", {chat_id: chatId, text: text, key: Client.newKey()});
            Client.call("chat_mark_read", {chat_id: chatId, up_to_message_id: messageId});
        }
        function onQuitRequested() { Qt.quit() }
    }

    View {
        id: connectionView
        view: "connection"
    }

    View {
        id: chatsView
        view: "chats"
        params: ({filter: "CHAT_FILTER_ALL"})
        limit: 500
        enabled: root.loggedIn
        onUpdated: Desktop.unread = unreadTotal()
        onReplaced: (oldId, newId) => {
            if (root.currentChatId === oldId)
                root.openChat(newId);
        }
    }

    View {
        id: typingView
        view: "typing"
        enabled: root.loggedIn
        onUpdated: {
            const t = {};
            for (let i = 0; i < count; ++i) {
                const r = get(i);
                t[r.chat_id] = r;
            }
            root.typing = t;
        }
    }

    // the daemon decides what deserves a popup; we draw it with KNotification
    View {
        id: notificationsView
        property var shown: ({})
        view: "notifications"
        enabled: root.loggedIn
        function show(id, item) {
            if (!ready || shown[id] === item.message_id)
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

    Component {
        id: chatListComponent
        ChatListPage {
            chats: chatsView
        }
    }

    Component {
        id: chatPageComponent
        ChatPage {}
    }

    // whatever stands between the user and the chats
    Loader {
        anchors.fill: parent
        z: 1000
        active: !root.loggedIn
        sourceComponent: Rectangle {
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
                text: Client.connected ? qsTr("Uruchamianie whatevrd…") : qsTr("Brak połączenia z whatevrd")
                explanation: Client.connected ? "" :
                    qsTr("Uruchom demona poleceniem:\nsystemctl --user enable --now whatevrd.socket\n\nGniazdo: %1\n%2")
                        .arg(Client.socketPath).arg(Client.lastError)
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
                text: root.connection.detail || qsTr("Brak połączenia z WhatsApp")
                elide: Text.ElideRight
            }
            QQC2.Button {
                visible: root.connection.can_reconnect === true
                text: qsTr("Połącz ponownie")
                icon.name: "view-refresh"
                onClicked: Client.call("daemon_reconnect")
            }
        }
    }
}
