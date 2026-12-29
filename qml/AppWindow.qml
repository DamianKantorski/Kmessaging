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
    // chat id -> TypingRow, for the list and the chat header, every service
    readonly property var typing: app.typing
    // a network through kmessaging-bridged (WhatsApp, Messenger, ...), or
    // null for Telegram
    readonly property var bridge: Bridges.client(Settings.currentService)
    // the service on show needs a login (or isn't there at all)
    readonly property bool isSession: Settings.currentService === "session"
    readonly property bool isLinked: Settings.currentService === "linked"
    readonly property bool needsLogin: isLinked ? false : isSession ? !SessionNet.ready : bridge ? bridge.needsLogin : !Telegram.ready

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
                telegramUnread: Telegram.unread
                telegramReady: Telegram.ready
                onAboutClicked: root.openAbout()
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
                        // Telegram, the bridged networks, Session
                        currentIndex: root.isLinked ? 2 + Bridges.names.length
                                      : root.isSession ? 1 + Bridges.names.length
                                      : root.bridge ? 1 + Bridges.names.indexOf(Settings.currentService) : 0
                        Layout.fillHeight: true
                        Layout.fillWidth: false
                        Layout.preferredWidth: root.sidebarFolded
                                               ? Kirigami.Units.iconSizes.large + Kirigami.Units.largeSpacing * 3
                                               : Kirigami.Units.gridUnit * 21
                        Behavior on Layout.preferredWidth {
                            NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.InOutQuad }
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
                        ChatListPane {
                            service: "session"
                            title: "Session"
                            chats: app.sessionChatsView
                            collapsed: root.sidebarFolded
                        }
                        ChatListPane {
                            service: "linked"
                            title: qsTr("Linked chats")
                            chats: app.linkedChatsView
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
                    sourceComponent: root.isSession ? sessionLogin : root.bridge ? bridgeLogin : telegramLogin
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
    function openAbout() {
        settingsLoader.active = true;
        settingsLoader.item.openAbout();
    }
    // the window of the linked chats: a new group, or that one
    function openLinked(id) {
        linkedLoader.active = true;
        linkedLoader.item.open(id);
    }
    Loader {
        id: linkedLoader
        active: false
        sourceComponent: LinkedChatsWindow { app: root.app }
    }
    // the last group gone while its list is on show
    function leaveLinked() {
        if (root.isLinked && LinkedChats.groups.length === 0)
            Settings.currentService = "whatsapp";
    }
    Connections {
        target: LinkedChats
        function onGroupsChanged() { root.leaveLinked() }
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
    Connections {
        target: FileLinks
        function onFailed(chatId, message) { root.showError(message) }
        function onPasswordToTell(name, password) {
            passwordDialog.name = name;
            passwordDialog.password = password;
            passwordDialog.open();
        }
    }
    // a link has gone without its password (Composer)
    Kirigami.PromptDialog {
        id: passwordDialog
        property string name: ""
        property string password: ""
        title: qsTr("The link has been sent")
        subtitle: qsTr("The password to %1 is not in the message. Pass it on some other way; you find it again in Settings, Storage.").arg(name)
        standardButtons: Kirigami.Dialog.Close
        customFooterActions: Kirigami.Action {
            text: qsTr("Copy the password")
            icon.name: "edit-copy"
            onTriggered: Desktop.copyText(passwordDialog.password)
        }
        QQC2.TextField {
            readOnly: true
            text: passwordDialog.password
            font.family: "monospace"
        }
    }
    Connections {
        target: Emotes
        function onFailed(chatId, message) { root.showError(message) }
    }

    function showError(text) {
        showPassiveNotification(text, "long");
    }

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
        leaveLinked();
        Desktop.window = root;
    }
    // remembered for the next window
    Component.onDestruction: {
        app.windowGeometry = Qt.rect(x, y, width, height);
        app.windowMaximized = visibility === Window.Maximized;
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
        id: sessionLogin
        Rectangle {
            color: Kirigami.Theme.backgroundColor
            Kirigami.Theme.colorSet: Kirigami.Theme.Window
            Kirigami.Theme.inherit: false
            SessionLoginPage {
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
}
