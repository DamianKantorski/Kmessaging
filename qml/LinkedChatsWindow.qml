import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// Linked chats: one person's chats on several networks as one conversation
// (src/linked/linkedchats.h). The groups down the left, like the settings'
// categories; the chosen one's name and chats on the right.
QQC2.ApplicationWindow {
    id: win

    required property var app

    title: qsTr("Linked chats")
    width: Kirigami.Units.gridUnit * (Desktop.phone ? 22 : 46)
    height: Kirigami.Units.gridUnit * (Desktop.phone ? 44 : 36)
    minimumWidth: Kirigami.Units.gridUnit * (Desktop.phone ? 15 : 34)
    minimumHeight: Kirigami.Units.gridUnit * 24
    // (Android gives a dialog the size it asks for, a window the whole screen)
    flags: Qt.platform.os === "android" ? Qt.Window : Qt.Dialog
    footer: KeyboardSpace {}
    header: PhoneBar {
        title: win.title
        onBack: win.close()
    }
    // (a phone's keyboard leaves room for the search and what it finds)
    readonly property bool writing: Desktop.phone && Qt.inputMethod.visible
    color: Kirigami.Theme.backgroundColor

    // the group being changed; "" for a new one
    property string groupId: ""
    // its chats: {chat, name, service, avatar}
    property var chosen: []
    readonly property var services: Bridges.names.concat(["telegram", "session"])

    function displayOf(service) {
        const b = Bridges.client(service);
        return b ? b.display : service === "telegram" ? "Telegram" : "Session";
    }
    function edit(id) {
        groupId = id;
        const g = id ? LinkedChats.group(id) : ({});
        chosen = g.members || [];
        nameField.text = g.name || "";
        search.text = "";
        refill();
    }
    // open(): a new one; open(id): that one
    function open(id) {
        edit(id || "");
        show();
        raise();
        requestActivate();
        if (!Desktop.phone) // (its keyboard would cover half of it)
            (id ? nameField : search).forceActiveFocus();
    }
    function toggle(row) {
        chosen = chosen.some(c => c.chat === row.chat)
            ? chosen.filter(c => c.chat !== row.chat)
            : chosen.concat([{chat: row.chat, name: row.name, service: row.service, avatar: row.avatar}]);
        refill();
    }

    // every chat of every network; those named like the chosen ones first
    ListModel { id: rows }
    function refill() {
        const words = s => (s || "").toLowerCase().split(/[\s,.()+-]+/).filter(w => w.length > 2);
        const like = new Set([].concat(...chosen.map(c => words(c.name))));
        const q = search.typed.trim().toLowerCase();
        const list = [];
        for (const service of services) {
            const chats = win.app.chatsFor(service);
            for (let i = 0; chats && i < chats.count; ++i) {
                const c = chats.get(i);
                const name = c.name || "";
                if (q && name.toLowerCase().indexOf(q) < 0)
                    continue;
                const picked = chosen.some(x => x.chat === c.id);
                list.push({chat: c.id, name: name, service: service, avatar: c.avatar_path || "", picked: picked,
                           group: c.type !== "CHAT_TYPE_DIRECT", last: c.last_ms || 0,
                           similar: !picked && words(name).some(w => like.has(w))});
            }
        }
        list.sort((a, b) => (b.similar - a.similar) || (b.last - a.last));
        rows.clear();
        list.slice(0, 300).forEach(r => rows.append(r));
    }

    Shortcut {
        sequences: [StandardKey.Cancel, StandardKey.Close, "Back"] // (a phone's)
        onActivated: win.close()
    }

    Kirigami.PromptDialog {
        id: removeDialog
        title: qsTr("Unlink these chats?")
        subtitle: qsTr("The group goes; the chats and their messages stay in their own networks.")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onAccepted: {
            const id = win.groupId;
            Workspace.closeChat(id);
            LinkedChats.remove(id);
            win.edit("");
        }
    }

    GridLayout {
        anchors.fill: parent
        columnSpacing: 0
        rowSpacing: 0
        // (on a phone the groups are above the one being changed)
        columns: Desktop.phone ? 1 : 3

        QQC2.ScrollView {
            visible: !win.writing
            Layout.fillHeight: !Desktop.phone
            Layout.fillWidth: Desktop.phone
            Layout.preferredHeight: Desktop.phone ? Math.min(contentHeight + Kirigami.Units.smallSpacing * 2, Kirigami.Units.gridUnit * 9) : -1
            Layout.preferredWidth: Kirigami.Units.gridUnit * 12
            QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff
            ListView {
                model: [{id: "", name: qsTr("New group"), members: []}].concat(LinkedChats.groups)
                topMargin: Kirigami.Units.smallSpacing
                spacing: Kirigami.Units.smallSpacing
                delegate: QQC2.ItemDelegate {
                    id: entry
                    required property var modelData
                    width: ListView.view.width - Kirigami.Units.smallSpacing * 2
                    x: Kirigami.Units.smallSpacing
                    highlighted: modelData.id === win.groupId
                    readonly property Component tint: RowTint {}
                    Component.onCompleted: if (Qt.platform.os === "windows") background = tint.createObject(entry, {row: entry})
                    onClicked: win.edit(modelData.id)
                    Accessible.name: title.text
                    contentItem: RowLayout {
                        Kirigami.Icon {
                            visible: entry.modelData.id === ""
                            source: "list-add"
                            Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                            Layout.preferredHeight: Layout.preferredWidth
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            QQC2.Label {
                                id: title
                                Layout.fillWidth: true
                                text: entry.modelData.name || (entry.modelData.members.length ? entry.modelData.members[0].name : "")
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }
                            Row {
                                visible: entry.modelData.members.length > 0
                                spacing: Kirigami.Units.smallSpacing
                                Repeater {
                                    model: entry.modelData.members
                                    delegate: NetworkIcon {
                                        required property var modelData
                                        service: modelData.service
                                        width: Kirigami.Units.iconSizes.small
                                        height: width
                                        opacity: modelData.here ? 1 : 0.45
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        Kirigami.Separator {
            Layout.fillHeight: !Desktop.phone
            Layout.fillWidth: Desktop.phone
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.largeSpacing

            QQC2.Label {
                visible: !win.writing
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Pick the chats of the same person on different networks. Their messages show together, in the order they were sent; each chat also stays where it was.")
                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
            }
            QQC2.TextField {
                id: nameField
                Layout.fillWidth: true
                placeholderText: win.chosen.length > 0 ? qsTr("Name (empty: %1)").arg(win.chosen[0].name) : qsTr("Name of the group")
                Accessible.name: qsTr("Name of the group")
                maximumLength: 100
            }
            Flow {
                Layout.fillWidth: true
                visible: win.chosen.length > 0
                spacing: Kirigami.Units.smallSpacing
                Repeater {
                    model: win.chosen
                    delegate: QQC2.Button {
                        id: chip
                        required property var modelData
                        onClicked: win.toggle(modelData)
                        Accessible.name: qsTr("Take out %1").arg(modelData.name)
                        QQC2.ToolTip.text: qsTr("Take out %1").arg(modelData.name) + " (" + win.displayOf(modelData.service) + ")"
                        QQC2.ToolTip.visible: hovered
                        implicitWidth: chipRow.implicitWidth + Kirigami.Units.largeSpacing * 2
                        contentItem: Item {
                            implicitHeight: chipRow.implicitHeight
                            RowLayout {
                                id: chipRow
                                anchors.centerIn: parent
                                NetworkIcon {
                                    service: chip.modelData.service
                                    Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                                }
                                QQC2.Label {
                                    text: chip.modelData.name
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    Layout.maximumWidth: Kirigami.Units.gridUnit * 10
                                }
                                Kirigami.Icon {
                                    source: "dialog-close"
                                    Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                                }
                            }
                        }
                    }
                }
            }
            QuietSearchField {
                id: search
                Layout.fillWidth: true
                placeholderText: qsTr("Search chats of all networks…")
                onTypedChanged: win.refill()
            }
            QQC2.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff
                ListView {
                    id: list
                    clip: true
                    model: rows
                    section.property: "similar"
                    section.delegate: Kirigami.ListSectionHeader {
                        required property string section
                        width: ListView.view.width
                        visible: win.chosen.length > 0
                        height: visible ? implicitHeight : 0
                        text: section === "true" ? qsTr("Similar names") : qsTr("All chats")
                    }
                    delegate: QQC2.CheckDelegate {
                        id: row
                        required property int index
                        required property string chat
                        required property string name
                        required property string service
                        required property string avatar
                        required property bool picked
                        required property bool group
                        width: ListView.view.width
                        checked: picked
                        text: name
                        onToggled: win.toggle({chat: chat, name: name, service: service, avatar: avatar})
                        contentItem: RowLayout {
                            spacing: Kirigami.Units.largeSpacing
                            Avatar {
                                path: row.avatar
                                name: row.name
                                group: row.group
                                implicitWidth: Kirigami.Units.iconSizes.medium
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: row.name
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }
                            NetworkIcon {
                                service: row.service
                                label: win.displayOf(row.service)
                                // (Material's check mark lies over the row's end)
                                Layout.rightMargin: Desktop.phone && row.indicator ? row.indicator.width + Kirigami.Units.largeSpacing * 2 : Kirigami.Units.largeSpacing
                            }
                        }
                    }
                    Kirigami.PlaceholderMessage {
                        anchors.centerIn: parent
                        visible: rows.count === 0
                        text: search.typed ? qsTr("Nothing found") : qsTr("No chats")
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                QQC2.Button {
                    visible: win.groupId !== ""
                    text: qsTr("Unlink…")
                    icon.name: "edit-delete"
                    onClicked: removeDialog.open()
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignRight
                    text: win.chosen.length < 2 ? qsTr("Pick at least two chats") : ""
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    elide: Text.ElideRight
                }
                QQC2.Button {
                    text: win.groupId ? qsTr("Save") : qsTr("Link the chats")
                    icon.name: "dialog-ok-apply"
                    highlighted: true
                    enabled: win.chosen.length >= 2
                    onClicked: {
                        const id = LinkedChats.save(win.groupId, nameField.text, win.chosen.map(c => c.chat));
                        if (id) {
                            win.close();
                            Workspace.openChat(id);
                        }
                    }
                }
                QQC2.Button {
                    visible: !Desktop.phone
                    text: qsTr("Close")
                    icon.name: "dialog-close"
                    onClicked: win.close()
                }
            }
        }
    }
}
