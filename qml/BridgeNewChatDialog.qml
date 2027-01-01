import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// a new chat on a bridged network: the people from your chats at once, then
// whoever the network's own search finds (Messenger: Facebook's search, which
// puts friends first). In group mode people are ticked instead, and the group
// gets made with an optional name.
Kirigami.Dialog {
    id: dialog

    required property var client
    property bool starting: false
    property string error: ""
    property string openWhenClosed: ""
    // group mode: id -> name of the ticked people
    property bool groupMode: false
    property var picked: ({})
    readonly property int pickedCount: Object.keys(picked).length
    readonly property var caps: client ? client.groupCaps : ({})
    readonly property bool canGroup: caps.min !== undefined

    // what to look for right away (from the chat list's search)
    property string startWith: ""
    function find(text) {
        startWith = text;
        open();
    }

    title: !client ? "" : groupMode ? qsTr("New %1 group").arg(client.display) : qsTr("New %1 chat").arg(client.display)
    preferredWidth: Kirigami.Units.gridUnit * 24
    preferredHeight: Kirigami.Units.gridUnit * 28
    padding: Kirigami.Units.largeSpacing
    standardButtons: Kirigami.Dialog.NoButton

    function toggle(p) {
        const next = Object.assign({}, picked);
        if (next[p.id])
            delete next[p.id];
        else
            next[p.id] = p.name;
        picked = next;
    }

    function makeGroup() {
        dialog.starting = true;
        dialog.error = "";
        dialog.client.createGroup(Object.keys(picked), groupName.text);
    }

    function pick(p) {
        if (groupMode) {
            toggle(p);
            return;
        }
        if (p.chat_id) {
            dialog.openWhenClosed = p.chat_id;
            dialog.close();
            return;
        }
        dialog.starting = true;
        dialog.error = "";
        dialog.client.startChat(p.id);
    }

    Connections {
        target: dialog.client
        function onChatStarted(chatId) {
            if (!dialog.starting)
                return;
            dialog.starting = false;
            dialog.openWhenClosed = chatId;
            dialog.close();
        }
        function onChatStartFailed(message) {
            dialog.starting = false;
            dialog.error = message;
        }
    }

    onOpened: {
        field.clear();
        error = "";
        starting = false;
        groupMode = false;
        picked = {};
        groupName.clear();
        client.findPeople("");
        // (setting it asks again)
        field.text = startWith;
        startWith = "";
        field.forceActiveFocus();
    }

    onClosed: {
        if (openWhenClosed) {
            const id = openWhenClosed;
            openWhenClosed = "";
            Qt.callLater(() => root.openChat(id));
        }
    }

    ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        QQC2.Switch {
            visible: dialog.canGroup
            text: qsTr("New group")
            checked: dialog.groupMode
            onToggled: {
                dialog.groupMode = checked;
                dialog.picked = {};
                dialog.error = "";
            }
        }

        QQC2.TextField {
            id: groupName
            Layout.fillWidth: true
            visible: dialog.groupMode && !!dialog.caps.name
            placeholderText: dialog.caps.name_required ? qsTr("Group name") : qsTr("Group name (optional)")
            maximumLength: dialog.caps.name_max || 32767
        }

        QQC2.Label {
            Layout.fillWidth: true
            visible: dialog.groupMode
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: Qt.alpha(Kirigami.Theme.textColor, 0.7)
            text: dialog.pickedCount === 0
                  ? qsTr("Tick at least %n people.", "", dialog.caps.min || 2)
                  : Object.values(dialog.picked).join(", ")
        }

        QuietSearchField {
            // Ctrl+F is the chat's search (ChatPane)
            shortcuts: []
            id: field
            Layout.fillWidth: true
            placeholderText: qsTr("Name")
            // the client waits for a pause in the typing before the network's search
            delaySearch: false
            onTypedChanged: dialog.client.findPeople(typed)
            Keys.onDownPressed: list.forceActiveFocus()
        }

        SearchingIndicator {
            Layout.fillWidth: true
            visible: !!dialog.client && (dialog.client.peopleSearching || dialog.starting)
            text: dialog.starting ? (dialog.groupMode ? qsTr("Making the group…") : qsTr("Opening the chat…"))
                                  : qsTr("Searching %1…").arg(dialog.client ? dialog.client.display : "")
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: text.length > 0
            type: Kirigami.MessageType.Warning
            text: dialog.error || (dialog.client ? dialog.client.peopleError : "")
        }

        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 20

            ListView {
                id: list
                model: dialog.client ? dialog.client.people : []
                clip: true
                keyNavigationEnabled: true

                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 2
                    visible: list.count === 0 && !!dialog.client && !dialog.client.peopleSearching
                    icon.name: "search"
                    text: field.typed.trim() ? qsTr("Nobody found") : qsTr("Type a name")
                    explanation: dialog.client && dialog.client.network === "signal"
                                 ? qsTr("People from your chats and your phone's contacts show up. Someone else is found by the whole phone number with the country code (+48…) or username (name.01).")
                                 : qsTr("People from your chats show up at once; others after a moment, from the network's search.")
                }

                delegate: QQC2.ItemDelegate {
                    required property var modelData
                    width: ListView.view.width
                    enabled: !dialog.starting
                    onClicked: dialog.pick(modelData)
                    Keys.onReturnPressed: dialog.pick(modelData)

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.largeSpacing
                        QQC2.CheckBox {
                            visible: dialog.groupMode
                            checked: !!dialog.picked[modelData.id]
                            onToggled: dialog.toggle(modelData)
                        }
                        Avatar {
                            Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                            Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                            path: modelData.avatar_path || ""
                            name: modelData.name || ""
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: modelData.name
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                visible: !dialog.groupMode
                                text: modelData.chat_id ? qsTr("Open the chat") : qsTr("New chat")
                                elide: Text.ElideRight
                                font: Kirigami.Theme.smallFont
                                color: Qt.alpha(Kirigami.Theme.textColor, 0.7)
                            }
                        }
                    }
                }
            }
        }

        QQC2.Button {
            Layout.alignment: Qt.AlignRight
            visible: dialog.groupMode
            icon.name: "resource-group-new"
            text: qsTr("Make the group")
            enabled: !dialog.starting && (!dialog.caps.name_required || groupName.text.trim() !== "")
                     && dialog.pickedCount >= (dialog.caps.min || 2)
                     && (!dialog.caps.max || dialog.pickedCount <= dialog.caps.max)
            onClicked: dialog.makeGroup()
        }
    }
}
