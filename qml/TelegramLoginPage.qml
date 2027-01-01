import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.prison as Prison
import Kmessaging

// Logging in to Telegram: a QR code for the phone, or the phone number, a
// code and maybe the two-step password. Telegram.authState says which step.
Item {
    id: page

    readonly property string step: Telegram.authState
    // the field of each step takes the keyboard as it appears
    onStepChanged: Qt.callLater(focusField)
    // opening the Telegram tab is enough to start; no extra click
    Component.onCompleted: {
        if (step === "off")
            Telegram.start();
        Qt.callLater(focusField);
    }
    function focusField() {
        const f = ({phone: phone, code: code, password: password, api: apiId})[step];
        if (f)
            f.forceActiveFocus();
    }

    QQC2.ScrollView {
        anchors.fill: parent
        leftPadding: Desktop.phone ? Kirigami.Units.largeSpacing * 1.5 : 0
        rightPadding: leftPadding
        contentWidth: availableWidth

        ColumnLayout {
            width: parent.width
            spacing: Kirigami.Units.largeSpacing

            Item { Layout.preferredHeight: Kirigami.Units.gridUnit * 2 }

            Kirigami.Heading {
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                level: 1
                text: qsTr("Telegram")
            }

            // --- not started
            ColumnLayout {
                visible: page.step === "off"
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                spacing: Kirigami.Units.largeSpacing
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Log in to see your Telegram chats here, beside WhatsApp.")
                }
                QQC2.Button {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Log in to Telegram")
                    icon.name: "go-next"
                    onClicked: Telegram.start()
                }
            }

            QQC2.BusyIndicator {
                visible: page.step === "starting" || page.step === "closing" || Telegram.busy
                running: visible
                Layout.alignment: Qt.AlignHCenter
            }

            // --- used by a newer version of the app, or this one has to change it
            DatabaseStatePage {
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                network: "Telegram"
                dataState: page.step
                canGoBack: Telegram.canGoBack
                failed: Telegram.lastError !== ""
                onMigrate: copy => Telegram.migrate(copy)
                onGoBack: Telegram.goBack()
            }

            // --- the database's key is in the wallet, and did not come from it
            // (why: the message below)
            ColumnLayout {
                visible: page.step === "key"
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                spacing: Kirigami.Units.largeSpacing
                QQC2.Button {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Try again")
                    icon.name: "view-refresh"
                    onClicked: Telegram.retryKey()
                }
                QQC2.Button {
                    Layout.alignment: Qt.AlignHCenter
                    flat: true
                    text: qsTr("Log in anew")
                    onClicked: Telegram.startOver()
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Logging in anew keeps the old data aside, in Telegram's folder.")
                    font: Kirigami.Theme.smallFont
                }
            }

            // --- the app's key
            ColumnLayout {
                visible: page.step === "api"
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                spacing: Kirigami.Units.largeSpacing
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    textFormat: Text.StyledText
                    onLinkActivated: link => Qt.openUrlExternally(link)
                    text: qsTr("Telegram lets an app in only with its own key. Make one at "
                               + "<a href=\"https://my.telegram.org/apps\">my.telegram.org</a> "
                               + "(API development tools) and enter it here. Everything stays on your computer.")
                }
                Kirigami.FormLayout {
                    Layout.fillWidth: true
                    QQC2.TextField {
                        id: apiId
                        Kirigami.FormData.label: qsTr("api_id:")
                        inputMethodHints: Qt.ImhDigitsOnly
                        validator: IntValidator { bottom: 1 }
                    }
                    QQC2.TextField {
                        id: apiHash
                        Kirigami.FormData.label: qsTr("api_hash:")
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 16
                    }
                }
                QQC2.Button {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Continue")
                    enabled: parseInt(apiId.text) > 0 && apiHash.text.trim().length >= 16
                    onClicked: Telegram.setApiKey(parseInt(apiId.text), apiHash.text)
                }
            }

            // --- QR code
            ColumnLayout {
                visible: page.step === "qr"
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                spacing: Kirigami.Units.largeSpacing
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    implicitWidth: Kirigami.Units.gridUnit * 14
                    implicitHeight: implicitWidth
                    color: "white"
                    radius: Kirigami.Units.cornerRadius
                    Prison.Barcode {
                        anchors.fill: parent
                        anchors.margins: Kirigami.Units.largeSpacing
                        barcodeType: Prison.Barcode.QRCode
                        content: Telegram.qrLink
                        foregroundColor: "black"
                        backgroundColor: "white"
                    }
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("On your phone open Telegram → Settings → Devices → Link Desktop Device, and point it at this code.")
                }
                QQC2.Button {
                    Layout.alignment: Qt.AlignHCenter
                    flat: true
                    icon.name: "smartphone"
                    text: qsTr("Log in with a phone number instead")
                    onClicked: Telegram.usePhone()
                }
            }

            // --- phone number
            ColumnLayout {
                visible: page.step === "phone"
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                spacing: Kirigami.Units.largeSpacing
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Your phone number, with the country code:")
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    QQC2.TextField {
                        id: phone
                        placeholderText: "+48 600 000 000"
                        inputMethodHints: Qt.ImhDialableCharactersOnly
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 12
                        onAccepted: if (text.length > 5) Telegram.setPhone(text)
                    }
                    QQC2.Button {
                        text: qsTr("Next")
                        enabled: phone.text.replace(/[^0-9]/g, "").length > 5
                        onClicked: Telegram.setPhone(phone.text)
                    }
                }
                QQC2.Button {
                    Layout.alignment: Qt.AlignHCenter
                    flat: true
                    icon.name: "view-barcode-qr"
                    text: qsTr("Log in with a QR code instead")
                    onClicked: Telegram.useQr()
                }
            }

            // --- the code
            ColumnLayout {
                visible: page.step === "code"
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                spacing: Kirigami.Units.largeSpacing
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Enter the code Telegram sent %1.").arg(Telegram.codeVia)
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    QQC2.TextField {
                        id: code
                        inputMethodHints: Qt.ImhDigitsOnly
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 8
                        horizontalAlignment: Text.AlignHCenter
                        onTextChanged: if (Telegram.codeLength > 0 && text.length === Telegram.codeLength) Telegram.checkCode(text)
                        onAccepted: Telegram.checkCode(text)
                    }
                    QQC2.Button {
                        text: qsTr("Log in")
                        enabled: code.text.length > 0
                        onClicked: Telegram.checkCode(code.text)
                    }
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    QQC2.Button {
                        flat: true
                        text: qsTr("Send the code again")
                        onClicked: Telegram.resendCode()
                    }
                    QQC2.Button {
                        flat: true
                        text: qsTr("Wrong number")
                        onClicked: Telegram.restartLogin()
                    }
                }
            }

            // --- two-step password
            ColumnLayout {
                visible: page.step === "password"
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                spacing: Kirigami.Units.largeSpacing
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    text: Telegram.passwordHint
                          ? qsTr("Your account has a password (hint: %1).").arg(Telegram.passwordHint)
                          : qsTr("Your account has a password.")
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    Kirigami.PasswordField {
                        id: password
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 12
                        onAccepted: Telegram.checkPassword(text)
                    }
                    QQC2.Button {
                        text: qsTr("Log in")
                        enabled: password.text.length > 0
                        onClicked: Telegram.checkPassword(password.text)
                    }
                }
            }

            // --- what only the official app does
            QQC2.Label {
                visible: page.step === "email" || page.step === "register"
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                text: page.step === "register"
                      ? qsTr("This number has no Telegram account yet. Create it in the Telegram app on your phone, then log in here.")
                      : qsTr("Telegram wants an email address for this account. Set it up in the Telegram app on your phone, then log in here.")
            }

            Kirigami.InlineMessage {
                visible: Telegram.lastError !== ""
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                text: Telegram.lastError
            }
        }
    }
}
