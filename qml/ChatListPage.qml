import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import WhatevrKde
import "Helpers.js" as H

Kirigami.ScrollablePage {
    id: page

    required property View chats
    property bool showArchived: false
    property string filter: "CHAT_FILTER_ALL"
    property var searchResults: []
    readonly property bool searching: searchField.text.length > 0

    title: showArchived ? qsTr("Zarchiwizowane") : qsTr("Czaty")

    View {
        id: filteredView
        view: "chats"
        params: ({filter: page.filter, archived: page.showArchived})
        limit: 500
        enabled: page.showArchived || page.filter !== "CHAT_FILTER_ALL"
    }

    NewChatDialog { id: newChatDialog }

    actions: [
        Kirigami.Action {
            icon.name: "list-add"
            text: qsTr("Nowy czat")
            tooltip: qsTr("Nowy czat (Ctrl+N)")
            displayHint: Kirigami.DisplayHint.IconOnly
            shortcut: "Ctrl+N"
            onTriggered: newChatDialog.open()
        },
        Kirigami.Action {
            icon.name: "go-previous"
            text: qsTr("Wróć do czatów")
            displayHint: Kirigami.DisplayHint.IconOnly
            visible: page.showArchived
            onTriggered: page.showArchived = false
        },
        Kirigami.Action {
            icon.name: "view-filter"
            text: qsTr("Pokaż")
            displayHint: Kirigami.DisplayHint.IconOnly
            Kirigami.Action {
                text: qsTr("Wszystkie")
                checkable: true
                checked: page.filter === "CHAT_FILTER_ALL"
                onTriggered: page.filter = "CHAT_FILTER_ALL"
            }
            Kirigami.Action {
                text: qsTr("Osoby")
                checkable: true
                checked: page.filter === "CHAT_FILTER_DIRECT"
                onTriggered: page.filter = "CHAT_FILTER_DIRECT"
            }
            Kirigami.Action {
                text: qsTr("Grupy")
                checkable: true
                checked: page.filter === "CHAT_FILTER_GROUPS"
                onTriggered: page.filter = "CHAT_FILTER_GROUPS"
            }
            Kirigami.Action { separator: true }
            Kirigami.Action {
                text: qsTr("Zarchiwizowane")
                icon.name: "archive-extract"
                checkable: true
                checked: page.showArchived
                onTriggered: page.showArchived = !page.showArchived
            }
        }
    ]

    header: QQC2.ToolBar {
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

    ListView {
        id: list
        model: page.searching ? page.searchResults
                              : (filteredView.enabled ? filteredView : page.chats)
        currentIndex: -1
        reuseItems: true

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: parent.width - Kirigami.Units.gridUnit * 4
            visible: list.count === 0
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
            highlighted: root.currentChatId === chat.id
            onClicked: {
                root.openChat(chat.id);
                if (page.searching)
                    searchField.clear();
            }

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: chatMenu.popup()
            }

            QQC2.Menu {
                id: chatMenu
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

            contentItem: RowLayout {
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
