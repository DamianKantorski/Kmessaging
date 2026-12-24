import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// The accounts of a network of kmessaging-bridged: who is logged in, in what
// state, logging out, and logging in again (the same account again goes
// through the steps once more, e.g. Messenger's PIN for the encrypted
// history), or another account.
Kirigami.Dialog {
    id: dialog

    property var client: null

    title: client ? qsTr("%1 accounts").arg(client.display) : ""
    padding: Kirigami.Units.largeSpacing
    preferredWidth: Kirigami.Units.gridUnit * 30
    standardButtons: Kirigami.Dialog.Close
    onClosed: {
        if (client && loggingIn)
            client.cancelLogin();
        loggingIn = false;
    }
    // straight to the login's steps
    function logIn() {
        loggingIn = true;
        open();
    }

    property bool loggingIn: false
    // the login step done: back to the list
    Connections {
        target: dialog.client
        function onStepChanged() {
            if (dialog.loggingIn && dialog.client.step.type === undefined && !dialog.client.busy && dialog.client.lastError === "")
                dialog.loggingIn = false;
        }
    }

    function stateText(state) {
        return ({
            CONNECTED: qsTr("Connected"),
            CONNECTING: qsTr("Connecting…"),
            BACKFILLING: qsTr("Fetching history…"),
            TRANSIENT_DISCONNECT: qsTr("Reconnecting…"),
            BAD_CREDENTIALS: qsTr("Needs a new login"),
            LOGGED_OUT: qsTr("Logged out"),
            UNKNOWN_ERROR: qsTr("Error")
        })[state] || state || qsTr("Starting…");
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        // --- the accounts
        ColumnLayout {
            visible: !dialog.loggingIn
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Repeater {
                model: dialog.client ? dialog.client.logins : []
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.largeSpacing
                    Kirigami.Icon {
                        source: "im-user"
                        implicitWidth: Kirigami.Units.iconSizes.medium
                        implicitHeight: implicitWidth
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: modelData.name || modelData.id
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: dialog.stateText(modelData.state) + (modelData.message ? " — " + modelData.message : "")
                            opacity: 0.75
                            font: Kirigami.Theme.smallFont
                            wrapMode: Text.WordWrap
                        }
                    }
                    QQC2.Button {
                        text: qsTr("Log out")
                        icon.name: "system-log-out"
                        onClicked: dialog.client.logout(modelData.id)
                    }
                }
            }
            QQC2.Label {
                Layout.fillWidth: true
                Layout.preferredWidth: Kirigami.Units.gridUnit * 26
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                wrapMode: Text.WordWrap
                opacity: 0.75
                text: qsTr("Logging in again with the same account keeps its chats; Messenger then asks for "
                           + "the secure storage PIN to bring the history of encrypted chats.")
            }
            QQC2.Button {
                text: qsTr("Log in again or add an account…")
                icon.name: "list-add-user"
                onClicked: dialog.loggingIn = true
            }
        }

        // --- the login steps, as on the login page
        BridgeLoginPage {
            visible: dialog.loggingIn
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 24
            client: dialog.client
        }
    }
}
