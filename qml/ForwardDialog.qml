import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// Forward one message into chats of the same service: tick one or more,
// search by name. The chats come from the window's chat list.
Kirigami.Dialog {
    id: dialog

    // the chat list View of the message's service
    property var chats: null
    property var message: null
    // ids ticked
    property var picked: []

    signal forwarded(int count)
    signal failed(string text)

    title: qsTr("Forward to…")
    preferredWidth: Kirigami.Units.gridUnit * 22
    preferredHeight: Kirigami.Units.gridUnit * 26
    padding: 0

    function forward(msg) {
        message = msg;
        picked = [];
        search.text = "";
        refill();
        open();
        search.forceActiveFocus();
    }

    ListModel { id: rows }
    function refill() {
        rows.clear();
        if (!chats)
            return;
        const q = search.text.trim().toLowerCase();
        for (let i = 0; i < chats.count; ++i) {
            const c = chats.get(i);
            if (c.read_only || (q && (c.name || "").toLowerCase().indexOf(q) < 0))
                continue;
            rows.append({chatId: c.id, name: c.name || "", avatar: c.avatar_path || "", group: c.type === "CHAT_TYPE_GROUP" || c.type === "CHAT_TYPE_COMMUNITY"});
        }
    }

    customFooterActions: [
        Kirigami.Action {
            text: dialog.picked.length > 1 ? qsTr("Forward to %1 chats").arg(dialog.picked.length) : qsTr("Forward")
            icon.name: "mail-forward"
            enabled: dialog.picked.length > 0
            onTriggered: {
                const n = dialog.picked.length;
                Messenger.call("message_forward", {message_id: dialog.message.id, chat_ids: dialog.picked,
                                                   key: Messenger.newKey()}, (res, err) => {
                    if (err)
                        dialog.failed(err.message);
                    else
                        dialog.forwarded(n);
                });
                dialog.close();
            }
        }
    ]

    ColumnLayout {
        spacing: 0
        Kirigami.SearchField {
            // Ctrl+F is the chat's search (ChatPane)
            focusSequences: []
            id: search
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            onTextChanged: dialog.refill()
        }
        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 20
            ListView {
                id: list
                clip: true
                model: rows
                delegate: QQC2.CheckDelegate {
                    id: row
                    required property string chatId
                    required property string name
                    required property string avatar
                    required property bool group
                    width: ListView.view.width
                    checked: dialog.picked.indexOf(chatId) >= 0
                    onToggled: {
                        const p = dialog.picked.filter(id => id !== chatId);
                        if (checked)
                            p.push(chatId);
                        dialog.picked = p;
                    }
                    contentItem: RowLayout {
                        spacing: Kirigami.Units.largeSpacing
                        Avatar {
                            path: row.avatar
                            name: row.name
                            group: row.group
                            Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                            Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: row.name
                            elide: Text.ElideRight
                        }
                    }
                }
                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 2
                    visible: list.count === 0
                    text: qsTr("No chats")
                }
            }
        }
    }
}
