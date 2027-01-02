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

    // A phone's keyboard put away is done with: a field that kept the focus
    // brought it back with the next menu or picture closed
    Connections {
        target: Qt.inputMethod
        enabled: Desktop.phone
        function onVisibleChanged() {
            if (Qt.inputMethod.visible)
                putAway.stop();
            else
                putAway.restart();
        }
    }
    Timer {
        id: putAway
        interval: 250
        onTriggered: {
            const field = root.activeFocusItem;
            if (!Qt.inputMethod.visible && root.inFront && field && field.cursorPosition !== undefined)
                field.focus = false;
        }
    }

    // another skin fades in (SettingsWindow.wear)
    readonly property alias oldLook: oldLook
    LookFade { id: oldLook; over: root }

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
            // less what a phone's keyboard covers of it (Android tells it in
            // the screen's own pixels, from the window's top). Of this page, not
            // of the window: Android 17 first makes the page end above the
            // keyboard and then takes that back. And all in one go, so that
            // no height in between is ever shown
            height: {
                let covered = 0;
                const keys = Qt.inputMethod.keyboardRectangle;
                if (Qt.platform.os === "android" && Qt.inputMethod.visible && keys.height > 0 && root.height > 0)
                    covered = Math.max(0, parent.mapToItem(null, 0, parent.height).y - keys.y / Screen.devicePixelRatio);
                return (parent.height - covered) / Settings.uiScale;
            }
            scale: Settings.uiScale
            transformOrigin: Item.TopLeft
            // a phone's settings are a window of their own: this one's page
            // goes first, and comes back after
            opacity: root.away ? 0 : 1
            layer.enabled: Desktop.phone && opacity > 0 && opacity < 1
            Behavior on opacity { enabled: Desktop.phone; NumberAnimation { duration: Motion.ms(root.away ? 90 : 200) } }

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
                            NumberAnimation { duration: Motion.ms(100); easing.type: Easing.InOutQuad }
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
                Rectangle {
                    anchors.fill: parent
                    z: 999
                    color: Kirigami.Theme.backgroundColor
                    opacity: root.needsLogin ? 1 : 0
                    visible: opacity > 0
                    Behavior on opacity { NumberAnimation { duration: Motion.ms(160) } }
                }
                Loader {
                    id: login
                    anchors.fill: parent
                    z: 1000
                    active: root.needsLogin
                    sourceComponent: root.isSession ? sessionLogin : root.bridge ? bridgeLogin : telegramLogin
                    onLoaded: loginComes.restart()
                    NumberAnimation { id: loginComes; target: login; property: "opacity"; from: 0; to: 1; duration: Motion.ms(200); easing.type: Easing.OutCubic }
                }
            }
        }
    }

    // a phone (Desktop.phone): one thing at a time over the whole window
    Component {
        id: phoneLayout
        PhoneLayout {
            id: pages
            Component.onCompleted: root.phoneChats = pages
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

    property bool away: false
    function openSettings() {
        settingsLoader.active = true;
        if (Desktop.phone && Motion.on) {
            away = true;
            leaving.start();
        } else {
            settingsLoader.item.open();
        }
    }
    function openAbout() {
        settingsLoader.active = true;
        settingsLoader.item.openAbout();
    }
    Timer {
        id: leaving
        interval: Motion.ms(90)
        onTriggered: settingsLoader.item.open()
    }
    Connections {
        target: settingsLoader.item
        function onVisibleChanged() { if (!settingsLoader.item.visible) root.away = false }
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
        // (what the composer could not tell before it was sent)
        function onTooLarge(chatId, path, caption, replyTo, maxSize) {
            const more = largeDialog.visible && largeDialog.chatId === chatId;
            largeDialog.paths = more ? largeDialog.paths.concat([path]) : [path];
            largeDialog.caption = (more && largeDialog.caption) || caption;
            largeDialog.replyTo = (more && largeDialog.replyTo) || replyTo;
            largeDialog.chatId = chatId;
            largeDialog.open();
        }
    }
    PromptBox {
        id: largeDialog
        property string chatId: ""
        property var paths: []
        property string caption: ""
        property string replyTo: ""
        maximumWidth: Kirigami.Units.gridUnit * 28
        title: qsTr("Too large for this network")
        subtitle: qsTr("Not sent: %1. It does not fit in what the network takes, a video not even in SD. It can go as a link instead.").arg(paths.map(p => p.split("/").pop()).join(", "))
                  + (Settings.linksExplained ? "" : "\n\n" + qsTr("The files go to Gofile (gofile.io), a service of its own, without an account; the chat gets a link to them. Whoever has the link can download them, and Gofile can read them, also when the chat itself is encrypted: lock them with a password to keep it out. It sees your IP address. It deletes the files after ten days without a download; you can delete them earlier in Settings, Storage."))
        standardButtons: Kirigami.Dialog.Cancel
        customFooterActions: Kirigami.Action {
            text: qsTr("Send as a link (Gofile)")
            icon.name: "link"
            onTriggered: {
                largeDialog.close();
                Settings.linksExplained = true;
                FileLinks.send(largeDialog.chatId, largeDialog.paths, largeDialog.caption, largeDialog.replyTo, Settings.linkLock,
                               FileLinks.newPassword(), Settings.linkLevel,
                               {tellPassword: Settings.linkTellPassword, reuse: Settings.linkReuse, ownPassword: false});
            }
        }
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
