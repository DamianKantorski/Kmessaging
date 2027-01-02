import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging
import "Helpers.js" as H

// The chat list, full or folded down to a column of avatars.
//   click: open (or bring forward) the chat in its tab
//   Ctrl+click or middle click: open it beside the chats of the current tab
Item {
    id: page
    // a network of kmessaging-bridged (Messenger, ...), or null
    readonly property var bridge: Bridges.client(service)
    // The dialogs are made when first opened, and only the one asked for:
    // there is a list per network, and all of them ready in each took about
    // 40 MB, mostly for nothing
    Loader {
        id: accountsLoader
        active: false
        sourceComponent: BridgeAccountsDialog { client: page.bridge }
    }
    Loader {
        id: newChatLoader
        active: false
        sourceComponent: page.bridge ? bridgeNewChat : page.service === "session" ? sessionNewChat : tgNewChat
    }
    Component {
        id: bridgeNewChat
        BridgeNewChatDialog { client: page.bridge }
    }
    Component {
        id: sessionNewChat
        SessionNewChatDialog {}
    }
    Component {
        id: tgNewChat
        TelegramNewChatDialog {}
    }
    function accountsDialog() {
        accountsLoader.active = true;
        return accountsLoader.item;
    }
    function newChatDialog() {
        newChatLoader.active = true;
        return newChatLoader.item;
    }

    required property View chats
    // whose chats these are: "whatsapp" or "telegram"
    property string service: "whatsapp"
    property string title: qsTr("Chats")
    property bool collapsed: false
    property bool showArchived: false
    property string filter: "CHAT_FILTER_ALL"
    // a Telegram chat folder (0: all chats)
    property int folderId: 0
    readonly property var folders: service === "telegram" ? Telegram.folders : []
    onFoldersChanged: {
        if (folderId > 0 && !folders.some(f => f.id === folderId))
            folderId = 0;
    }
    property var searchResults: []
    // the text the shown results are for: while it differs, a search is under way
    property string searchedFor: ""
    function endSearch() { searchField.clear(); }
    readonly property bool typing: searchField.activeFocus
    readonly property bool searching: !collapsed && searchField.typed.length > 0

    View {
        id: filteredView
        service: page.service
        view: "chats"
        params: ({filter: page.filter, archived: page.showArchived, folder: page.folderId})
        limit: 500
        enabled: page.showArchived || page.filter !== "CHAT_FILTER_ALL" || page.folderId > 0
    }

    function openNewChat() {
        if (page.service === "linked")
            root.openLinked("");
        else
            page.newChatDialog().open();
    }

    Shortcut {
        sequence: "Ctrl+N"
        enabled: page.visible
        onActivated: page.openNewChat()
    }

    ScaledMenu {
        id: filterMenu
        QQC2.MenuItem {
            text: qsTr("All")
            checkable: true
            checked: page.filter === "CHAT_FILTER_ALL"
            onTriggered: page.filter = "CHAT_FILTER_ALL"
        }
        QQC2.MenuItem {
            text: qsTr("People")
            checkable: true
            checked: page.filter === "CHAT_FILTER_DIRECT"
            onTriggered: page.filter = "CHAT_FILTER_DIRECT"
        }
        QQC2.MenuItem {
            text: qsTr("Groups")
            checkable: true
            checked: page.filter === "CHAT_FILTER_GROUPS"
            onTriggered: page.filter = "CHAT_FILTER_GROUPS"
        }
        QQC2.MenuItem {
            text: qsTr("Blocked")
            checkable: true
            checked: page.filter === "CHAT_FILTER_BLOCKED"
            onTriggered: page.filter = "CHAT_FILTER_BLOCKED"
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: qsTr("Archived")
            icon.name: "archive-extract"
            checkable: true
            checked: page.showArchived
            onTriggered: page.showArchived = !page.showArchived
        }
    }

    // the header's buttons, as big as the settings say (Appearance)
    component HeaderButton: QQC2.ToolButton {
        display: QQC2.AbstractButton.IconOnly
        icon.width: Math.round(Kirigami.Units.iconSizes.smallMedium * Settings.headerIconScale)
        icon.height: Math.round(Kirigami.Units.iconSizes.smallMedium * Settings.headerIconScale)
        QQC2.ToolTip.text: text
        QQC2.ToolTip.visible: hovered
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        QQC2.ToolBar {
            Layout.fillWidth: true
            position: QQC2.ToolBar.Header
            contentItem: GridLayout {
                // folded: the buttons stack; open: title and buttons in a row
                flow: page.collapsed ? GridLayout.TopToBottom : GridLayout.LeftToRight
                rows: page.collapsed ? 5 : 1
                columnSpacing: 0
                rowSpacing: 0
                HeaderButton {
                    visible: page.showArchived && !page.collapsed
                    icon.name: "go-previous"
                    text: qsTr("Back to chats")
                    onClicked: page.showArchived = false
                }
                Kirigami.Heading {
                    visible: !page.collapsed
                    level: 2
                    text: page.showArchived ? qsTr("Archived") : page.title
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.smallSpacing
                }
                HeaderButton {
                    // the same person's chats on several networks as one
                    icon.name: "link-symbolic"
                    text: qsTr("Link chats of different networks")
                    visible: page.service !== "linked"
                    Layout.alignment: Qt.AlignHCenter
                    onClicked: root.openLinked("")
                }
                HeaderButton {
                    // a new chat: by phone number (WhatsApp), from the
                    // contacts or by @username (Telegram)
                    icon.name: "list-add"
                    text: page.service === "linked" ? qsTr("Link chats of different networks") : qsTr("New chat (Ctrl+N)")
                    Layout.alignment: Qt.AlignHCenter
                    onClicked: page.openNewChat()
                }
                HeaderButton {
                    // a bridged network's accounts: log out, log in again
                    visible: !!page.bridge
                    icon.name: "system-users"
                    text: qsTr("Accounts")
                    Layout.alignment: Qt.AlignHCenter
                    onClicked: page.accountsDialog().open()
                }
                HeaderButton {
                    id: filterButton
                    visible: !page.collapsed
                    icon.name: "view-filter"
                    text: qsTr("Show")
                    // (a finger leaves no pointer to open it at)
                    onClicked: Desktop.phone ? filterMenu.popup(filterButton, 0, filterButton.height) : filterMenu.popup()
                }
                HeaderButton {
                    icon.name: "configure"
                    text: qsTr("Settings (Ctrl+,)")
                    Layout.alignment: Qt.AlignHCenter
                    onClicked: root.openSettings()
                }
                HeaderButton {
                    visible: !Desktop.phone
                    icon.name: page.collapsed ? "sidebar-expand-left" : "sidebar-collapse-left"
                    text: page.collapsed ? qsTr("Expand the list (Ctrl+B)") : qsTr("Collapse the list to avatars (Ctrl+B)")
                    Layout.alignment: Qt.AlignHCenter
                    onClicked: Workspace.sidebarCollapsed = !Workspace.sidebarCollapsed
                }
            }
        }

        // Session: its network is reached through a path of nodes, which
        // takes a while; until then nothing comes or goes
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: page.service === "session" && !page.collapsed && SessionNet.ready && !SessionNet.online
            type: SessionNet.error ? Kirigami.MessageType.Error : Kirigami.MessageType.Information
            text: SessionNet.error || qsTr("Connecting to the Session network…")
        }
        // a bridged network that logged the account out: its chats are still
        // here, and without this they would look alive
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !!page.bridge && page.bridge.loggedOut && !page.collapsed
            type: Kirigami.MessageType.Error
            text: qsTr("%1 has logged this device out. New messages don't come and yours are not sent until you log in again; the chats stay.").arg(page.title)
            actions: [
                Kirigami.Action {
                    text: qsTr("Log in again")
                    icon.name: "system-log-in"
                    onTriggered: page.accountsDialog().logIn()
                }
            ]
        }
        // a downloaded update, waiting for the app to quit
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: (Updater.state === Updater.Ready || Updater.state === Updater.Installing) && !page.collapsed
            type: Kirigami.MessageType.Positive
            text: Updater.state === Updater.Installing ? qsTr("Installing Kmessaging %1…").arg(Updater.availableVersion)
                  : Updater.switching
                  ? (Updater.availableDev ? qsTr("The development version Kmessaging dev %1 is ready; it replaces this stable version.")
                                          : qsTr("The stable Kmessaging %1 is ready; it replaces this development version.")).arg(Updater.availableVersion)
                  : qsTr("Kmessaging %1 is ready to install.").arg(Updater.availableVersion)
            actions: [
                Kirigami.Action {
                    visible: Updater.state === Updater.Ready
                    text: Updater.asksPassword ? qsTr("Install…") : qsTr("Restart and update")
                    icon.name: Updater.asksPassword ? "system-software-update" : "system-reboot"
                    onTriggered: Updater.restartAndUpdate()
                }
            ]
        }
        QQC2.ToolBar {
            visible: !page.collapsed
            Layout.fillWidth: true
            contentItem: QuietSearchField {
                // Ctrl+F: here while no chat is open; with one, it searches the chat
                shortcuts: Workspace.focusChat ? [] : [StandardKey.Find]
                id: searchField
                placeholderText: qsTr("Search chats…")
                // a bridged network searches its local list: no need to wait for the typing to stop
                delaySearch: !page.bridge
                onAccepted: {
                    const q = typed;
                    if (!q) {
                        page.searchResults = [];
                        page.searchedFor = "";
                        return;
                    }
                    Messenger.callOn(page.service, "search_chats", {query: q, limit: 100}, (res, err) => {
                        if (searchField.typed !== q)
                            return;
                        page.searchResults = res ? res.chats : [];
                        page.searchedFor = q;
                    });
                }
            }
        }

        SearchingIndicator {
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.largeSpacing
            Layout.rightMargin: Kirigami.Units.largeSpacing
            visible: page.searching && page.searchedFor !== searchField.typed
            text: qsTr("Searching…")
        }

        // Telegram's chat folders, as in its own apps: all chats, then each folder
        ListView {
            id: folderBar
            visible: !page.collapsed && page.folders.length > 0 && !page.searching
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? Kirigami.Units.gridUnit * 2 : 0
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            orientation: ListView.Horizontal
            spacing: Kirigami.Units.smallSpacing
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: [{id: 0, name: qsTr("All chats")}].concat(page.folders)
            WheelHandler {
                onWheel: ev => folderBar.contentX = Math.max(0, Math.min(folderBar.contentWidth - folderBar.width,
                                                                         folderBar.contentX - ev.angleDelta.y - ev.angleDelta.x))
            }
            delegate: QQC2.Button {
                required property var modelData
                anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                flat: !checked
                checkable: true
                checked: page.folderId === modelData.id
                text: modelData.name
                onClicked: {
                    page.folderId = modelData.id;
                    page.showArchived = false;
                }
            }
        }

        QQC2.ScrollView {
            id: chatScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff
            QQC2.ScrollBar.vertical: ThinScrollBar {
                parent: chatScroll
                z: 1
                x: chatScroll.mirrored ? 0 : chatScroll.width - width
                y: chatScroll.topPadding
                height: chatScroll.availableHeight
            }

    ListView {
        id: list
        readonly property var wanted: page.searching ? page.searchResults
                                                     : (filteredView.enabled ? filteredView : page.chats)
        // (a row kept for use again shows the old list's chat in the new one)
        function take() {
            reuseItems = false;
            model = wanted;
            reuseItems = true;
        }
        onWantedChanged: take()
        Component.onCompleted: take()
        currentIndex: -1
        clip: true

        // the search above knows the chats that are here; for somebody never
        // written to, or long ago, the network is asked (as "+" does)
        footer: QQC2.ItemDelegate {
            readonly property bool there: page.searching && (!!page.bridge || page.service === "telegram")
            width: ListView.view.width
            visible: there
            height: there ? implicitHeight : 0
            icon.name: "search"
            text: page.service === "telegram" ? qsTr("Search for people on Telegram…")
                                              : qsTr("Search for people on %1…").arg(page.title)
            onClicked: {
                const q = searchField.typed;
                searchField.clear();
                page.newChatDialog().find(q);
            }
        }

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: parent.width - Kirigami.Units.gridUnit * 4
            visible: list.count === 0 && !page.collapsed && !(page.searching && page.searchedFor !== searchField.typed)
            icon.name: page.searching ? "search" : "dialog-messages"
            text: page.searching ? qsTr("Nothing found")
                                 : (page.chats.ready ? qsTr("No chats") : qsTr("Loading…"))
        }

        delegate: QQC2.ItemDelegate {
            id: del
            required property var model
            required property int index
            // a View row has `item`; a search result is the row itself
            readonly property var chat: model.item !== undefined ? model.item : model.modelData
            readonly property bool isGroup: chat.type === "CHAT_TYPE_GROUP" || chat.type === "CHAT_TYPE_COMMUNITY"
            readonly property string typingText: H.typingLine(root.typing[chat.id], isGroup)
            readonly property bool hasUnread: chat.unread > 0 || chat.marked_unread

            width: ListView.view.width
            highlighted: !Desktop.phone && Workspace.currentChats.indexOf(chat.id) >= 0
            readonly property Component tint: RowTint {}
            Component.onCompleted: if (Qt.platform.os === "windows") background = tint.createObject(del, {row: del})
            onClicked: {
                if (Desktop.keyboardModifiers() & Qt.ControlModifier)
                    Workspace.openBeside(chat.id);
                else
                    root.openChat(chat.id);
                if (page.searching)
                    searchField.clear();
            }
            // (the button's own: the finger lifted after it is no click)
            onPressAndHold: {
                if (!Desktop.phone)
                    return;
                chatMenu.active = true;
                chatMenu.item.popup();
            }

            QQC2.ToolTip.text: chat.name + (typingText ? " — " + typingText : "")
            QQC2.ToolTip.visible: page.collapsed && hovered
            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

            TapHandler {
                acceptedButtons: Qt.RightButton
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus // (a finger has no buttons: it would do)
                onTapped: {
                    chatMenu.active = true;
                    chatMenu.item.popup();
                }
            }
            TapHandler {
                enabled: !Desktop.phone
                acceptedDevices: PointerDevice.TouchScreen
                longPressThreshold: 0.3
                onLongPressed: {
                    chatMenu.active = true;
                    chatMenu.item.popup();
                }
            }
            TapHandler {
                acceptedButtons: Qt.MiddleButton
                onTapped: Workspace.openBeside(del.chat.id)
            }

            // made at the first right click: one ready in every row of every
            // network's list was most of what the lists take
            Loader {
                id: chatMenu
                active: false
                sourceComponent: ScaledMenu {
                    parent: del
                    QQC2.MenuItem {
                        text: qsTr("Open in a new tab")
                        visible: !Desktop.phone
                        height: visible ? implicitHeight : 0
                        icon.name: "tab-new"
                        onTriggered: Workspace.openChat(del.chat.id)
                    }
                    QQC2.MenuItem {
                        text: qsTr("Open beside the current chat")
                        visible: !Desktop.phone
                        height: visible ? implicitHeight : 0
                        icon.name: "view-split-left-right"
                        enabled: Workspace.count > 0
                        onTriggered: Workspace.openBeside(del.chat.id)
                    }
                    QQC2.MenuSeparator {
                        visible: !Desktop.phone
                        height: visible ? implicitHeight : 0
                    }
                    QQC2.MenuItem {
                        text: del.chat.pinned ? qsTr("Unpin") : qsTr("Pin")
                        icon.name: "pin"
                        onTriggered: Messenger.call("chat_pin", {chat_id: del.chat.id, pinned: !del.chat.pinned})
                    }
                    QQC2.MenuItem {
                        text: del.chat.muted ? qsTr("Unmute") : qsTr("Mute")
                        icon.name: del.chat.muted ? "notifications" : "notifications-disabled"
                        onTriggered: Messenger.call("chat_mute", {chat_id: del.chat.id, muted: !del.chat.muted, duration_ms: 0})
                    }
                    QQC2.MenuItem {
                        visible: page.service === "linked"
                        height: visible ? implicitHeight : 0
                        text: qsTr("Change the linked chats…")
                        icon.name: "document-edit"
                        onTriggered: root.openLinked(del.chat.id)
                    }
                    QQC2.MenuItem {
                        visible: page.service !== "linked"
                        height: visible ? implicitHeight : 0
                        text: del.chat.archived ? qsTr("Unarchive") : qsTr("Archive")
                        icon.name: "archive-insert"
                        onTriggered: Messenger.call("chat_archive", {chat_id: del.chat.id, archived: !del.chat.archived})
                    }
                    QQC2.MenuItem {
                        text: qsTr("Mark as read")
                        icon.name: "mail-mark-read"
                        enabled: del.hasUnread
                        onTriggered: root.markChatRead(del.chat.id)
                    }
                    QQC2.MenuItem {
                        visible: !!del.chat.blockable
                        height: visible ? implicitHeight : 0
                        text: del.chat.blocked ? qsTr("Unblock") : qsTr("Block…")
                        icon.name: del.chat.blocked ? "dialog-ok-apply" : "dialog-cancel"
                        onTriggered: root.blockChat(del.chat)
                    }
                }
            }

            contentItem: Loader {
                sourceComponent: page.collapsed ? avatarOnly : expandedRow
            }

            // folded: the avatar, its unread count on its shoulder
            Component {
                id: avatarOnly
                Item {
                    implicitHeight: av.implicitHeight
                    Avatar {
                        id: av
                        anchors.horizontalCenter: parent.horizontalCenter
                        path: del.chat.avatar_path || ""
                        name: del.chat.name
                        group: del.isGroup
                    }
                    Rectangle {
                        visible: del.hasUnread
                        anchors.right: av.right
                        anchors.top: av.top
                        anchors.rightMargin: -Kirigami.Units.smallSpacing
                        radius: height / 2
                        color: del.chat.muted ? Qt.alpha(Kirigami.Theme.textColor, 0.75) : Kirigami.Theme.positiveTextColor
                        border.color: Kirigami.Theme.backgroundColor
                        border.width: 2
                        height: badge.implicitHeight + 4
                        width: Math.max(height, badge.implicitWidth + Kirigami.Units.smallSpacing * 2)
                        QQC2.Label {
                            id: badge
                            anchors.centerIn: parent
                            text: del.chat.unread > 0 ? del.chat.unread : ""
                            color: "white"
                            font.pixelSize: Settings.listSmallPixelSize
                        }
                    }
                    Rectangle {
                        visible: !!del.typingText
                        anchors.left: av.left
                        anchors.bottom: av.bottom
                        width: Kirigami.Units.smallSpacing * 3
                        height: width
                        radius: width / 2
                        color: Kirigami.Theme.positiveTextColor
                        border.color: Kirigami.Theme.backgroundColor
                        border.width: 2
                    }
                }
            }

            Component {
                id: expandedRow
                RowLayout {
                    spacing: Kirigami.Units.largeSpacing

                    Avatar {
                        path: del.chat.avatar_path || ""
                        name: del.chat.name
                        group: del.isGroup
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0

                        RowLayout {
                            Layout.fillWidth: true
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: del.chat.name
                                elide: Text.ElideRight
                                font.weight: del.hasUnread ? Font.Bold : Font.Normal
                                font.pixelSize: Settings.listPixelSize
                                textFormat: Text.PlainText
                            }
                            QQC2.Label {
                                text: Desktop.formatListTime(del.chat.last_ms)
                                font.pixelSize: Settings.listSmallPixelSize
                                color: del.hasUnread && !del.chat.muted ? Kirigami.Theme.positiveTextColor : Qt.alpha(Kirigami.Theme.textColor, 0.75)
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            QQC2.Label {
                                visible: !del.typingText && del.chat.preview !== undefined && del.chat.preview.from_me
                                text: H.statusText(del.chat.preview ? del.chat.preview.status : "")
                                color: del.chat.preview && del.chat.preview.status === "MESSAGE_STATUS_FAILED" ? Kirigami.Theme.negativeTextColor
                                     : H.isRead(del.chat.preview ? del.chat.preview.status : "") ? Kirigami.Theme.linkColor : Qt.alpha(Kirigami.Theme.textColor, 0.75)
                                font.pixelSize: Settings.listSmallPixelSize
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: del.typingText || (del.chat.preview ? del.chat.preview.text : "")
                                color: del.typingText ? Kirigami.Theme.positiveTextColor : Kirigami.Theme.textColor
                                font.italic: !!del.typingText
                                font.pixelSize: Settings.listPixelSize
                                elide: Text.ElideRight
                                maximumLineCount: 1
                                textFormat: Text.PlainText
                            }
                            Kirigami.Icon {
                                visible: !!del.chat.blocked
                                source: "dialog-cancel"
                                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                            }
                            Kirigami.Icon {
                                visible: del.chat.muted
                                source: "notifications-disabled"
                                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                            }
                            Kirigami.Icon {
                                visible: del.chat.pinned
                                source: "pin"
                                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                            }
                            Rectangle {
                                visible: del.hasUnread
                                radius: height / 2
                                color: del.chat.muted ? Qt.alpha(Kirigami.Theme.textColor, 0.75) : Kirigami.Theme.positiveTextColor
                                Layout.preferredHeight: unreadLabel.implicitHeight + 2
                                Layout.preferredWidth: Math.max(Layout.preferredHeight, unreadLabel.implicitWidth + Kirigami.Units.smallSpacing * 2)
                                QQC2.Label {
                                    id: unreadLabel
                                    anchors.centerIn: parent
                                    text: del.chat.unread > 0 ? del.chat.unread : ""
                                    color: "white"
                                    font.pixelSize: Settings.listSmallPixelSize
                                }
                            }
                        }
                    }
                }
            }
        }
    }
        }
    }
}
