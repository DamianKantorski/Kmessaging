import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// Session has no login: an account is a key made here, or brought back from
// its recovery password (13 words, shown in Session's settings).
Item {
    id: page

    // "choose", "create" or "restore"
    property string mode: "choose"
    // an account can be made or brought back
    readonly property bool usable: SessionNet.available && !SessionNet.locked && SessionNet.dataState === ""

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.gridUnit * 4, Kirigami.Units.gridUnit * 26)
        spacing: Kirigami.Units.largeSpacing

        Kirigami.Heading {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: "Session"
        }
        QQC2.Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            visible: !SessionNet.available
            text: qsTr("This build of Kmessaging has no Session (built without libsession-util).")
        }

        // ------------------------------------------------ what to do
        ColumnLayout {
            Layout.fillWidth: true
            visible: page.usable && page.mode === "choose"
            spacing: Kirigami.Units.largeSpacing
            QQC2.Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Messages without a phone number: your account is a key on this computer, and your Session ID is what others write to.")
                color: Qt.alpha(Kirigami.Theme.textColor, 0.8)
            }
            QQC2.Button {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: Kirigami.Units.gridUnit * 16
                text: qsTr("Create an account")
                icon.name: "list-add-user"
                onClicked: { page.mode = "create"; nameField.forceActiveFocus(); }
            }
            QQC2.Button {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: Kirigami.Units.gridUnit * 16
                text: qsTr("I have an account")
                icon.name: "document-import"
                onClicked: { page.mode = "restore"; wordsField.forceActiveFocus(); }
            }
        }

        // ------------------------------------------------ a new account
        ColumnLayout {
            Layout.fillWidth: true
            visible: page.usable && page.mode === "create"
            spacing: Kirigami.Units.smallSpacing
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Your name, as others see it. You can change it later.")
            }
            QQC2.TextField {
                id: nameField
                Layout.fillWidth: true
                placeholderText: qsTr("Display name")
                maximumLength: 100
                enabled: !SessionNet.busy
                onAccepted: createButton.clicked()
            }
        }

        // ------------------------------------------------ an existing one
        ColumnLayout {
            Layout.fillWidth: true
            visible: page.usable && page.mode === "restore"
            spacing: Kirigami.Units.smallSpacing
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Your recovery password: the 13 words in Session's settings, under Recovery Password.")
            }
            QQC2.TextArea {
                id: wordsField
                Layout.fillWidth: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 4
                wrapMode: TextEdit.Wrap
                placeholderText: qsTr("thirteen words, separated by spaces")
                // nothing for a phone's keyboard to learn, or to hold back
                inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase | Qt.ImhSensitiveData
                enabled: !SessionNet.busy
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Your contacts and conversations come back from the network; earlier messages do not.")
                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                font: Kirigami.Theme.smallFont
            }
        }

        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            visible: SessionNet.error !== ""
            text: SessionNet.error
            color: Kirigami.Theme.negativeTextColor
        }

        DatabaseStatePage {
            Layout.fillWidth: true
            network: "Session"
            dataState: SessionNet.dataState
            canGoBack: SessionNet.canGoBack
            failed: SessionNet.error !== ""
            onMigrate: copy => SessionNet.migrate(copy)
            onGoBack: SessionNet.goBack()
        }

        // --------------------------- the key is in the wallet, and did not come
        ColumnLayout {
            Layout.fillWidth: true
            visible: SessionNet.locked
            spacing: Kirigami.Units.largeSpacing
            QQC2.Button {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Try again")
                icon.name: "view-refresh"
                onClicked: SessionNet.retryKey()
            }
            QQC2.Button {
                Layout.alignment: Qt.AlignHCenter
                flat: true
                text: qsTr("Start with another account")
                onClicked: SessionNet.startOver()
            }
            QQC2.Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("The old account's data is kept aside. With its recovery password you can bring the account back here.")
                font: Kirigami.Theme.smallFont
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            visible: page.usable && page.mode !== "choose"
            QQC2.Button {
                text: qsTr("Back")
                icon.name: "go-previous"
                enabled: !SessionNet.busy
                onClicked: page.mode = "choose"
            }
            QQC2.Button {
                id: createButton
                visible: page.mode === "create"
                text: qsTr("Create")
                icon.name: "dialog-ok"
                // (a phone's keyboard keeps the word being typed to itself
                // until it is committed)
                enabled: !SessionNet.busy && (nameField.text + nameField.preeditText).trim().length > 0
                onClicked: {
                    Qt.inputMethod.commit();
                    SessionNet.createAccount(nameField.text);
                }
            }
            QQC2.Button {
                visible: page.mode === "restore"
                text: qsTr("Restore")
                icon.name: "dialog-ok"
                enabled: !SessionNet.busy && wordsField.text.trim().split(/\s+/).length >= 12
                onClicked: SessionNet.restoreAccount(wordsField.text)
            }
        }
        QQC2.BusyIndicator {
            Layout.alignment: Qt.AlignHCenter
            visible: SessionNet.busy
            running: visible
        }
    }
}
