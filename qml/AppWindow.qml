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

    // looked at: what is on show counts as read, and is not told about. (On
    // Android the window stays active behind other apps)
    readonly property bool inFront: active && (!Desktop.phone || Qt.application.state === Qt.ApplicationActive)

    // on a phone: the chat in front of the list (which chat: Workspace's)
    property bool chatWanted: false
    readonly property bool chatShown: Desktop.phone && chatWanted && Workspace.focusChat !== ""
    function showList() {
        chatWanted = false;
    }
    // the keyboard goes with the field it was for: it would go on writing into
    // the list's search behind the chat
    onChatShownChanged: {
        if (!Desktop.phone)
            return;
        if (activeFocusItem)
            activeFocusItem.focus = false;
        Qt.inputMethod.hide();
    }

    title: "Kmessaging"
    minimumWidth: Kirigami.Units.gridUnit * (Desktop.phone ? 15 : 20)
    minimumHeight: Kirigami.Units.gridUnit * 20
    // the size it had before it was last let go (Wayland keeps no
    // position; X11 gets it back too)
    width: app.windowGeometry.width > 0 ? app.windowGeometry.width : Kirigami.Units.gridUnit * (Desktop.phone ? 22 : 64)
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
            height: (parent.height - keyboard) / Settings.uiScale
            // what a phone's keyboard covers of it (Android tells it in the
            // screen's own pixels, from the window's top)
            readonly property real keyboard: Qt.platform.os === "android" && Qt.inputMethod.visible && Qt.inputMethod.keyboardRectangle.height > 0
                                             ? Math.max(0, root.height - Qt.inputMethod.keyboardRectangle.y / Screen.devicePixelRatio) : 0
            scale: Settings.uiScale
            transformOrigin: Item.TopLeft

            Loader {
                anchors.fill: parent
                sourceComponent: Desktop.phone ? phoneLayout : desktopLayout
            }
        }

    }

    // side by side: the networks, their chats, the tabs with the open ones
    Component {
        id: desktopLayout
        RowLayout {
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

                    ChatLists {
                        folded: root.sidebarFolded
                        Layout.fillHeight: true
                        Layout.fillWidth: false
                        Layout.preferredWidth: root.sidebarFolded
                                               ? Kirigami.Units.iconSizes.large + Kirigami.Units.largeSpacing * 3
                                               : Kirigami.Units.gridUnit * 21
                        Behavior on Layout.preferredWidth {
                            NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.InOutQuad }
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

    // a phone (Desktop.phone): one thing at a time over the whole window, the
    // list with the networks under it, or a chat with an arrow back
    Component {
        id: phoneLayout
        Item {
            ColumnLayout {
                anchors.fill: parent
                spacing: 0
                visible: !root.chatShown
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ChatLists {
                        id: phoneLists
                        Component.onCompleted: root.phoneChats = phoneLists
                        anchors.fill: parent
                    }
                    Loader {
                        anchors.fill: parent
                        z: 1000
                        active: root.needsLogin
                        sourceComponent: root.isSession ? sessionLogin : root.bridge ? bridgeLogin : telegramLogin
                    }
                }
                Kirigami.Separator {
                    Layout.fillWidth: true
                    visible: phoneRail.visible
                }
                ServiceRail {
                    id: phoneRail
                    // (a search needs the room for what it finds)
                    visible: !phoneLists.searching && !(Qt.inputMethod.visible && Qt.inputMethod.keyboardRectangle.height > 0)
                    Layout.fillWidth: true
                    horizontal: true
                    telegramUnread: Telegram.unread
                    telegramReady: Telegram.ready
                }
            }
            // (a pane is one chat's for good, as in the tabs)
            Repeater {
                model: root.chatShown ? [Workspace.focusChat] : []
                delegate: ChatPane {
                    required property string modelData
                    anchors.fill: parent
                    chatId: modelData
                    focused: true
                }
            }
        }
    }

    function openChat(chatId) { app.openChat(chatId) }
    function markChatRead(chatId, upTo) { app.markChatRead(chatId, upTo) }

    // keyboard: tabs like a browser
    Shortcut { sequence: "Ctrl+W"; onActivated: Desktop.phone ? root.showList() : Workspace.closeCurrent() }
    Shortcut { sequences: [StandardKey.Back]; enabled: root.chatShown; onActivated: root.showList() }
    Shortcut { sequences: [StandardKey.Back]; enabled: !root.chatShown && !!root.phoneChats && root.phoneChats.searching; onActivated: root.phoneChats.endSearch() }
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
        function onReused(name) { root.showPassiveNotification(qsTr("%1 was on Gofile already: its link has been sent").arg(name)) }
        function onPasswordToTell(name, password) {
            passwordDialog.name = name;
            passwordDialog.password = password;
            passwordDialog.open();
        }
    }
    // a link has gone without its password (Composer)
    // once, when there is an account messages can come to
    Timer {
        running: Desktop.phone && !Settings.backgroundExplained && !root.needsLogin && !root.isLinked && root.inFront
        interval: 3000
        onTriggered: {
            if (Desktop.ownBackgroundSwitch() !== "")
                backgroundDialog.open();
            Settings.backgroundExplained = true;
        }
    }
    PromptBox {
        id: backgroundDialog
        title: qsTr("Messages with the screen off")
        subtitle: qsTr("%1 phones stop apps soon after the screen goes dark, and messages then come late. To get them at once, open the app's details, tap “Battery usage” and turn on “Allow background activity”. You find this again in Settings, Messages.").arg(Desktop.ownBackgroundSwitch())
        standardButtons: Kirigami.Dialog.Close
        customFooterActions: Kirigami.Action {
            text: qsTr("Open")
            icon.name: "configure"
            onTriggered: {
                backgroundDialog.close();
                Desktop.openAppDetails();
            }
        }
    }

    // blocked after a question, unblocked at once
    function blockChat(chat) {
        if (chat.blocked) {
            setBlocked(chat.id, chat.name, false);
            return;
        }
        blockDialog.chatId = chat.id;
        blockDialog.name = chat.name;
        blockDialog.open();
    }
    function setBlocked(chatId, name, on) {
        Messenger.call("chat_block", {chat_id: chatId, blocked: on}, (res, err) => {
            if (err)
                root.showError((on ? qsTr("Could not block %1: %2") : qsTr("Could not unblock %1: %2")).arg(name).arg(err.message));
            else
                root.showPassiveNotification((on ? qsTr("%1 is blocked") : qsTr("%1 is no longer blocked")).arg(name));
        });
    }
    PromptBox {
        id: blockDialog
        property string chatId: ""
        property string name: ""
        maximumWidth: Kirigami.Units.gridUnit * 26
        title: qsTr("Block %1?").arg(name)
        subtitle: qsTr("They won't be able to write to you or call you, on your other devices too. They are not told. Blocked people are in the chat list's filter menu, where you can unblock them.")
        standardButtons: Kirigami.Dialog.Cancel
        customFooterActions: Kirigami.Action {
            text: qsTr("Block")
            icon.name: "dialog-cancel"
            onTriggered: {
                blockDialog.close();
                root.setBlocked(blockDialog.chatId, blockDialog.name, true);
            }
        }
    }

    PromptBox {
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

    // a picture or a film, on a phone: it has a place for them
    function goesToGallery(path) {
        return Qt.platform.os === "android" && !!path && /^(image|video)\//.test(Desktop.mimeOf(path));
    }
    property bool savingOne: false
    // the lists of the phone's layout
    property var phoneChats: null
    function saveInGallery(path) {
        savingOne = true;
        Desktop.saveAll([path], "");
    }
    Connections {
        target: Desktop
        enabled: root.savingOne
        function onSavedAll(saved, failed) {
            root.savingOne = false;
            if (saved > 0)
                root.showPassiveNotification(qsTr("Saved in the gallery, album Kmessaging"));
            else
                root.showError(qsTr("Could not save the file"));
        }
    }

    function showError(text) {
        showPassiveNotification(text, "long");
    }

    // (Android's back is a request to close)
    onClosing: close => {
        if (root.chatShown) {
            close.accepted = false;
            root.showList();
            return;
        }
        if (root.phoneChats && root.phoneChats.searching) {
            close.accepted = false;
            root.phoneChats.endSearch();
            return;
        }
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
