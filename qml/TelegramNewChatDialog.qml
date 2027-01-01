import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// a new Telegram chat: pick a contact, or find somebody by @username or
// phone number; opens the chat (nothing is sent until you write)
Kirigami.Dialog {
    id: dialog

    property bool busy: false
    property string error: ""
    property var results: []
    property string openWhenClosed: ""
    // the query the shown results are for, so a slow answer can't overwrite
    // a newer one
    property string asked: ""

    // what to look for right away (from the chat list's search)
    property string startWith: ""
    function find(text) {
        startWith = text;
        open();
    }

    title: qsTr("New Telegram chat")
    preferredWidth: Kirigami.Units.gridUnit * 24
    preferredHeight: Kirigami.Units.gridUnit * 28
    padding: Kirigami.Units.largeSpacing
    standardButtons: Kirigami.Dialog.NoButton

    function search(text) {
        const q = text.trim();
        asked = q;
        busy = true;
        error = "";
        Messenger.callOn("telegram", "contacts_search", {query: q}, (res, err) => {
            if (dialog.asked !== q)
                return;
            busy = false;
            if (err) {
                error = err.message;
                results = [];
                return;
            }
            results = res.results || [];
        });
    }

    function pick(r) {
        if (r.kind === "chat") {
            dialog.openWhenClosed = r.id;
            dialog.close();
            return;
        }
        busy = true;
        Messenger.callOn("telegram", "chat_ensure_direct", {user_id: r.id}, (res, err) => {
            busy = false;
            if (err || !res || !res.chat_id) {
                error = err ? err.message : qsTr("Could not open the chat.");
                return;
            }
            // open it once the dialog has handed focus back
            dialog.openWhenClosed = res.chat_id;
            dialog.close();
        });
    }

    onOpened: {
        field.clear();
        results = [];
        error = "";
        field.text = startWith;
        startWith = "";
        search(field.typed);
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

        QuietSearchField {
            // Ctrl+F is the chat's search (ChatPane)
            shortcuts: []
            id: field
            Layout.fillWidth: true
            placeholderText: qsTr("Name, @username or phone number")
            delaySearch: true
            onAccepted: dialog.search(typed)
            Keys.onDownPressed: list.forceActiveFocus()
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: dialog.error.length > 0
            type: Kirigami.MessageType.Warning
            text: dialog.error
        }

        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 20

            ListView {
                id: list
                model: dialog.results
                clip: true
                keyNavigationEnabled: true

                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 2
                    visible: list.count === 0 && !dialog.busy
                    icon.name: "search"
                    text: field.typed.trim() ? qsTr("Nobody found") : qsTr("No contacts")
                    explanation: qsTr("Somebody who isn't in your contacts: their @username, or their phone number with the country code.")
                }

                QQC2.BusyIndicator {
                    anchors.centerIn: parent
                    visible: dialog.busy && list.count === 0
                    running: visible
                }

                delegate: QQC2.ItemDelegate {
                    required property var modelData
                    width: ListView.view.width
                    enabled: !dialog.busy
                    onClicked: dialog.pick(modelData)
                    Keys.onReturnPressed: dialog.pick(modelData)

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.largeSpacing
                        Avatar {
                            Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                            Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                            path: modelData.avatar_path || ""
                            name: modelData.name || ""
                            group: modelData.kind === "chat"
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: modelData.name + (modelData.bot ? " · " + qsTr("bot") : "")
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                visible: !!modelData.detail
                                text: modelData.detail || ""
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                font: Kirigami.Theme.smallFont
                                color: Qt.alpha(Kirigami.Theme.textColor, 0.7)
                            }
                        }
                    }
                }
            }
        }
    }
}
