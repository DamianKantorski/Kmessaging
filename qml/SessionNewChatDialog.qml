import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// a new Session chat: by the other person's Session ID (66 characters,
// starting with 05), the one way Session finds anyone
Kirigami.Dialog {
    id: dialog

    property bool starting: false
    property string error: ""
    property string openWhenClosed: ""
    readonly property string typed: idField.text.trim().toLowerCase()

    title: qsTr("New Session chat")
    preferredWidth: Kirigami.Units.gridUnit * 26
    padding: Kirigami.Units.largeSpacing
    standardButtons: Kirigami.Dialog.NoButton

    onOpened: {
        idField.text = "";
        dialog.error = "";
        idField.forceActiveFocus();
    }
    onClosed: {
        if (openWhenClosed) {
            const id = openWhenClosed;
            openWhenClosed = "";
            Qt.callLater(() => root.openChat(id));
        }
    }

    function start() {
        if (!SessionNet.isSessionId(dialog.typed))
            return;
        dialog.starting = true;
        dialog.error = "";
        Messenger.callOn("session", "start_chat", {session_id: dialog.typed}, (res, err) => {
            dialog.starting = false;
            if (err) {
                dialog.error = err.message;
                return;
            }
            dialog.openWhenClosed = res.chat_id;
            dialog.close();
        });
    }

    ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Their Session ID: 66 characters starting with 05, in their Session app under their name.")
        }
        QQC2.TextField {
            id: idField
            Layout.fillWidth: true
            placeholderText: "05…"
            font.family: "monospace"
            inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
            enabled: !dialog.starting
            onAccepted: dialog.start()
        }
        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            visible: dialog.typed.length > 0 && !SessionNet.isSessionId(dialog.typed)
            text: qsTr("Not a Session ID yet (%1 of 66 characters)").arg(dialog.typed.length)
            color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
            font: Kirigami.Theme.smallFont
        }
        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            visible: dialog.error !== ""
            text: dialog.error
            color: Kirigami.Theme.negativeTextColor
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            QQC2.BusyIndicator {
                visible: dialog.starting
                running: visible
                Layout.preferredHeight: Kirigami.Units.iconSizes.medium
            }
            QQC2.Button {
                text: qsTr("Cancel")
                onClicked: dialog.close()
            }
            QQC2.Button {
                text: qsTr("Start chat")
                icon.name: "dialog-ok"
                enabled: !dialog.starting && SessionNet.isSessionId(dialog.typed)
                onClicked: dialog.start()
            }
        }
    }
}
