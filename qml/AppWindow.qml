import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// The window: made when it is wanted and destroyed after a while in the
// tray (Desktop.windowLoaded), so the tabs, lists and pictures it holds give
// their memory back. What keeps running without it (connections, unread
// counts, notifications) lives in Main.qml, the `app` here.
Kirigami.ApplicationWindow {
    id: root
    required property var app

    // the list folds to avatars on request, or by itself when the window is
    // too narrow for both it and a chat
    readonly property bool sidebarFolded: Workspace.sidebarCollapsed
                                          || (width < Kirigami.Units.gridUnit * 42 && Workspace.count > 0)
    readonly property bool wide: width > Kirigami.Units.gridUnit * 40
    readonly property var connection: app.connection
    readonly property bool loggedIn: app.loggedIn
    // chat id -> TypingRow, for the list and the chat header, both services
    readonly property var typing: app.typing
    readonly property bool onTelegram: Settings.currentService === "telegram"
    // a network through kmessaging-bridged (Messenger, ...), or null
    readonly property var bridge: Bridges.client(Settings.currentService)
    // the service on show needs a login (or isn't there at all)
    readonly property bool needsLogin: bridge ? !bridge.ready : onTelegram ? !Telegram.ready : !root.loggedIn

    title: "Kmessaging"
    minimumWidth: Kirigami.Units.gridUnit * 20
    minimumHeight: Kirigami.Units.gridUnit * 20
    // the size it had before it was last let go (Wayland keeps no
    // position; X11 gets it back too)
    width: app.windowGeometry.width > 0 ? app.windowGeometry.width : Kirigami.Units.gridUnit * 64
    height: app.windowGeometry.height > 0 ? app.windowGeometry.height : Kirigami.Units.gridUnit * 44
    visible: true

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
                whatsappUnread: app.waUnread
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
                        currentIndex: root.bridge ? 2 + Bridges.names.indexOf(Settings.currentService)
                                                  : root.onTelegram ? 1 : 0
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
                            chats: app.chatsView
                            collapsed: root.sidebarFolded
                        }
                        ChatListPane {
                            service: "telegram"
                            title: "Telegram"
                            chats: app.tgChatsView
                            collapsed: root.sidebarFolded
                        }
                        Repeater {
                            model: Bridges.names
                            delegate: ChatListPane {
                                required property string modelData
                                required property int index
                                service: modelData
                                title: Bridges.client(modelData).display
                                chats: app.bridgeChats[index] || null
                                collapsed: root.sidebarFolded
                            }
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
                    sourceComponent: root.bridge ? bridgeLogin : root.onTelegram ? telegramLogin : whatsappLogin
                }
            }
        }
        }

    }

    function openChat(chatId) { app.openChat(chatId) }
    function markChatRead(chatId, upTo) { app.markChatRead(chatId, upTo) }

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
        sourceComponent: SettingsWindow {}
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

    onActiveChanged: app.sendSession()
    onVisibleChanged: app.sendSession()

    onClosing: close => {
        if (Desktop.trayAvailable) {
            close.accepted = false;
            root.hide();
        }
    }

    Component.onCompleted: {
        if (app.windowGeometry.width > 0 && Qt.platform.pluginName === "xcb") {
            x = app.windowGeometry.x;
            y = app.windowGeometry.y;
        }
        if (app.windowMaximized)
            showMaximized();
        Settings.attachZoom(root);
        Desktop.window = root;
    }
    // remembered for the next window
    Component.onDestruction: {
        app.windowGeometry = Qt.rect(x, y, width, height);
        app.windowMaximized = visibility === Window.Maximized;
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
    Component {
        id: bridgeLogin
        Rectangle {
            color: Kirigami.Theme.backgroundColor
            BridgeLoginPage {
                anchors.fill: parent
                client: root.bridge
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
