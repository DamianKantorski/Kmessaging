import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import WhatevrKde
import "Helpers.js" as H

// The chat list, full or folded down to a column of avatars.
//   click: open (or bring forward) the chat in its tab
//   Ctrl+click or middle click: open it beside the chats of the current tab
Item {
    id: page

    required property View chats
    property bool collapsed: false
    property bool showArchived: false
    property string filter: "CHAT_FILTER_ALL"
    property var searchResults: []
    readonly property bool searching: !collapsed && searchField.text.length > 0

    View {
        id: filteredView
        view: "chats"
        params: ({filter: page.filter, archived: page.showArchived})
        limit: 500
        enabled: page.showArchived || page.filter !== "CHAT_FILTER_ALL"
    }

    NewChatDialog { id: newChatDialog }

    Shortcut {
        sequence: "Ctrl+N"
        onActivated: newChatDialog.open()
    }

    QQC2.Menu {
        id: filterMenu
        QQC2.MenuItem {
            text: qsTr("Wszystkie")
            checkable: true
            checked: page.filter === "CHAT_FILTER_ALL"
            onTriggered: page.filter = "CHAT_FILTER_ALL"
        }
        QQC2.MenuItem {
            text: qsTr("Osoby")
            checkable: true
            checked: page.filter === "CHAT_FILTER_DIRECT"
            onTriggered: page.filter = "CHAT_FILTER_DIRECT"
        }
        QQC2.MenuItem {
            text: qsTr("Grupy")
            checkable: true
            checked: page.filter === "CHAT_FILTER_GROUPS"
            onTriggered: page.filter = "CHAT_FILTER_GROUPS"
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: qsTr("Zarchiwizowane")
            icon.name: "archive-extract"
            checkable: true
            checked: page.showArchived
            onTriggered: page.showArchived = !page.showArchived
        }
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
                rows: page.collapsed ? 4 : 1
                columnSpacing: 0
                rowSpacing: 0
                QQC2.ToolButton {
                    visible: page.showArchived && !page.collapsed
                    icon.name: "go-previous"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Wróć do czatów")
                    onClicked: page.showArchived = false
                }
                Kirigami.Heading {
                    visible: !page.collapsed
                    level: 2
                    text: page.showArchived ? qsTr("Zarchiwizowane") : qsTr("Czaty")
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.smallSpacing
                }
                QQC2.ToolButton {
                    icon.name: "list-add"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Nowy czat (Ctrl+N)")
                    Layout.alignment: Qt.AlignHCenter
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: newChatDialog.open()
                }
                QQC2.ToolButton {
                    visible: !page.collapsed
                    icon.name: "view-filter"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Pokaż")
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: filterMenu.popup()
                }
                QQC2.ToolButton {
                    icon.name: "configure"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Ustawienia (Ctrl+,)")
                    Layout.alignment: Qt.AlignHCenter
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: root.openSettings()
                }
                QQC2.ToolButton {
                    icon.name: page.collapsed ? "sidebar-expand-left" : "sidebar-collapse-left"
                    display: QQC2.AbstractButton.IconOnly
                    text: page.collapsed ? qsTr("Rozwiń listę (Ctrl+B)") : qsTr("Zwiń listę do awatarów (Ctrl+B)")
                    Layout.alignment: Qt.AlignHCenter
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: Workspace.sidebarCollapsed = !Workspace.sidebarCollapsed
                }
            }
        }

        QQC2.ToolBar {
            visible: !page.collapsed
            Layout.fillWidth: true
            contentItem: Kirigami.SearchField {
                id: searchField
                placeholderText: qsTr("Szukaj czatów…")
                delaySearch: true
                onAccepted: {
                    if (!text) {
                        page.searchResults = [];
                        return;
                    }
                    Client.call("search_chats", {query: text, limit: 100}, (res, err) => {
                        if (res && searchField.text === text)
                            page.searchResults = res.chats;
                    });
                }
            }
        }

        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff

    ListView {
        id: list
        model: page.searching ? page.searchResults
                              : (filteredView.enabled ? filteredView : page.chats)
        currentIndex: -1
        reuseItems: true
        clip: true

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: parent.width - Kirigami.Units.gridUnit * 4
            visible: list.count === 0 && !page.collapsed
            icon.name: page.searching ? "search" : "dialog-messages"
            text: page.searching ? qsTr("Nic nie znaleziono")
                                 : (page.chats.ready ? qsTr("Brak czatów") : qsTr("Wczytywanie…"))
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
            highlighted: Workspace.currentChats.indexOf(chat.id) >= 0
            onClicked: {
                if (Desktop.keyboardModifiers() & Qt.ControlModifier)
                    Workspace.openBeside(chat.id);
                else
                    root.openChat(chat.id);
                if (page.searching)
                    searchField.clear();
            }

            QQC2.ToolTip.text: chat.name + (typingText ? " — " + typingText : "")
            QQC2.ToolTip.visible: page.collapsed && hovered
            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: chatMenu.popup()
            }
            TapHandler {
                acceptedButtons: Qt.MiddleButton
                onTapped: Workspace.openBeside(del.chat.id)
            }

            QQC2.Menu {
                id: chatMenu
                QQC2.MenuItem {
                    text: qsTr("Otwórz w nowej karcie")
                    icon.name: "tab-new"
                    onTriggered: Workspace.openChat(del.chat.id)
                }
                QQC2.MenuItem {
                    text: qsTr("Otwórz obok bieżącego czatu")
                    icon.name: "view-split-left-right"
                    enabled: Workspace.count > 0
                    onTriggered: Workspace.openBeside(del.chat.id)
                }
                QQC2.MenuSeparator {}
                QQC2.MenuItem {
                    text: del.chat.pinned ? qsTr("Odepnij") : qsTr("Przypnij")
                    icon.name: "pin"
                    onTriggered: Client.call("chat_pin", {chat_id: del.chat.id, pinned: !del.chat.pinned})
                }
                QQC2.MenuItem {
                    text: del.chat.muted ? qsTr("Włącz powiadomienia") : qsTr("Wycisz")
                    icon.name: del.chat.muted ? "notifications" : "notifications-disabled"
                    onTriggered: Client.call("chat_mute", {chat_id: del.chat.id, muted: !del.chat.muted, duration_ms: 0})
                }
                QQC2.MenuItem {
                    text: del.chat.archived ? qsTr("Przywróć z archiwum") : qsTr("Archiwizuj")
                    icon.name: "archive-insert"
                    onTriggered: Client.call("chat_archive", {chat_id: del.chat.id, archived: !del.chat.archived})
                }
                QQC2.MenuItem {
                    text: qsTr("Oznacz jako przeczytany")
                    icon.name: "mail-mark-read"
                    enabled: del.hasUnread
                    onTriggered: Client.call("chat_mark_read", {chat_id: del.chat.id})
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
                        color: del.chat.muted ? Kirigami.Theme.disabledTextColor : Kirigami.Theme.positiveTextColor
                        border.color: Kirigami.Theme.backgroundColor
                        border.width: 2
                        height: badge.implicitHeight + 4
                        width: Math.max(height, badge.implicitWidth + Kirigami.Units.smallSpacing * 2)
                        QQC2.Label {
                            id: badge
                            anchors.centerIn: parent
                            text: del.chat.unread > 0 ? del.chat.unread : ""
                            color: "white"
                            font: Kirigami.Theme.smallFont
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
                                textFormat: Text.PlainText
                            }
                            QQC2.Label {
                                text: Desktop.formatListTime(del.chat.last_ms)
                                font: Kirigami.Theme.smallFont
                                color: del.hasUnread && !del.chat.muted ? Kirigami.Theme.positiveTextColor : Kirigami.Theme.disabledTextColor
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            QQC2.Label {
                                visible: !del.typingText && del.chat.preview !== undefined && del.chat.preview.from_me
                                text: H.statusText(del.chat.preview ? del.chat.preview.status : "")
                                color: H.isRead(del.chat.preview ? del.chat.preview.status : "") ? Kirigami.Theme.linkColor : Kirigami.Theme.disabledTextColor
                                font: Kirigami.Theme.smallFont
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: del.typingText || (del.chat.preview ? del.chat.preview.text : "")
                                color: del.typingText ? Kirigami.Theme.positiveTextColor : Kirigami.Theme.disabledTextColor
                                font.italic: !!del.typingText
                                elide: Text.ElideRight
                                maximumLineCount: 1
                                textFormat: Text.PlainText
                            }
                            Kirigami.Icon {
                                visible: del.chat.muted
                                source: "notifications-disabled"
                                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                                color: Kirigami.Theme.disabledTextColor
                            }
                            Kirigami.Icon {
                                visible: del.chat.pinned
                                source: "pin"
                                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                                color: Kirigami.Theme.disabledTextColor
                            }
                            Rectangle {
                                visible: del.hasUnread
                                radius: height / 2
                                color: del.chat.muted ? Kirigami.Theme.disabledTextColor : Kirigami.Theme.positiveTextColor
                                Layout.preferredHeight: unreadLabel.implicitHeight + 2
                                Layout.preferredWidth: Math.max(Layout.preferredHeight, unreadLabel.implicitWidth + Kirigami.Units.smallSpacing * 2)
                                QQC2.Label {
                                    id: unreadLabel
                                    anchors.centerIn: parent
                                    text: del.chat.unread > 0 ? del.chat.unread : ""
                                    color: "white"
                                    font: Kirigami.Theme.smallFont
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
