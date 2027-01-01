import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.prison as Prison
import Kmessaging

// Logging in to a network of kmessaging-bridged (Messenger, ...). The
// network's connector decides the steps (bridgev2 login steps): a form of
// fields, cookies from its website, or a code to show and wait on. This page
// draws whichever comes; client.step holds it.
Item {
    id: page

    required property var client
    readonly property var step: client ? client.step : ({})
    readonly property string stepType: step && step.type ? step.type : ""
    readonly property var fields: stepType === "user_input" && step.user_input ? (step.user_input.fields || []) : []
    // the cookies step's instructions and paste box: asked for, or the only way
    readonly property bool cookiesByHand: byHand.checked || !client || !client.webLoginAvailable
    // the answers of the form on show, by field id
    property var answers: ({})
    onStepChanged: {
        answers = {};
        Qt.callLater(() => { if (fieldRepeater.count > 0 && fieldRepeater.itemAt(0)) fieldRepeater.itemAt(0).takeFocus(); });
    }

    // the code to type on the phone, "" for none. With WhatsApp on this very
    // phone one has to leave for it, so the code (and the next one) goes along
    readonly property string code: stepType === "display_and_wait" && step.display_and_wait && step.display_and_wait.type === "code"
                                   ? step.display_and_wait.data : ""
    readonly property bool sameDevice: code !== "" && !!client && client.network === "whatsapp" && Desktop.whatsAppHere()
    readonly property string codeAway: Qt.platform.os === "android" && Qt.application.state !== Qt.ApplicationActive ? code : ""
    onCodeAwayChanged: Desktop.showLoginCode(codeAway === "" ? "" : qsTr("Code for %1: %2").arg(client.display).arg(codeAway),
                                             client && client.network === "whatsapp" ? qsTr("In WhatsApp: Linked devices, Link a device, Link with phone number instead.") : "")
    Component.onDestruction: if (codeAway !== "") Desktop.showLoginCode("", "")

    function submitForm() {
        const input = {};
        for (const f of page.fields)
            input[f.id] = page.answers[f.id] !== undefined ? page.answers[f.id]
                        : (f.type === "select" && f.options && f.options.length ? f.options[0].value : (f.default_value || ""));
        page.client.submitLogin(input);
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
                level: 1
                text: page.client ? page.client.display : ""
            }

            // --- the bridge doesn't run (yet)
            Kirigami.PlaceholderMessage {
                visible: page.client && !page.client.daemonUp
                Layout.fillWidth: true
                Layout.maximumWidth: Kirigami.Units.gridUnit * 28
                Layout.alignment: Qt.AlignHCenter
                icon.name: "network-disconnect"
                text: page.client && page.client.bridgeError !== ""
                      ? qsTr("%1 can't be started").arg(page.client.display) : qsTr("Starting…")
                explanation: page.client ? page.client.bridgeError : ""
            }

            // --- how to log in
            ColumnLayout {
                // (no ways to log in: the network did not start, and the
                // message below says why)
                visible: page.client && page.client.daemonUp && page.stepType === "" && page.client.flows.length > 0
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: Kirigami.Units.gridUnit * 28
                spacing: Kirigami.Units.largeSpacing

                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Log in to see your %1 chats here, beside the others. Choose how:")
                          .arg(page.client ? page.client.display : "")
                }
                Repeater {
                    model: page.client ? page.client.flows : []
                    delegate: QQC2.ItemDelegate {
                        required property var modelData
                        Layout.fillWidth: true
                        enabled: !!page.client && !page.client.busy
                        onClicked: page.client.startLogin(modelData.id)
                        contentItem: RowLayout {
                            spacing: Kirigami.Units.largeSpacing
                            Kirigami.Icon {
                                source: modelData.id.indexOf("lite") >= 0 || modelData.id.indexOf("native") >= 0
                                        ? "dialog-password" : "internet-web-browser"
                                implicitWidth: Kirigami.Units.iconSizes.medium
                                implicitHeight: implicitWidth
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: modelData.name
                                    font.bold: true
                                    elide: Text.ElideRight
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: modelData.description
                                    wrapMode: Text.WordWrap
                                    opacity: 0.75
                                    font: Kirigami.Theme.smallFont
                                }
                            }
                            Kirigami.Icon {
                                source: "go-next"
                                implicitWidth: Kirigami.Units.iconSizes.small
                                implicitHeight: implicitWidth
                            }
                        }
                    }
                }
                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    visible: true
                    type: Kirigami.MessageType.Warning
                    text: qsTr("This is not an official client. The network may ask you to confirm the login, "
                               + "or in rare cases limit the account.")
                }
            }

            // --- a form: username, password, a code, a choice...
            ColumnLayout {
                visible: page.stepType === "user_input"
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                Layout.maximumWidth: Kirigami.Units.gridUnit * 22
                spacing: Kirigami.Units.largeSpacing

                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: page.step.instructions || ""
                    visible: text !== ""
                }
                Repeater {
                    id: fieldRepeater
                    model: page.fields
                    delegate: ColumnLayout {
                        id: fieldBox
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.smallSpacing
                        function takeFocus() {
                            if (input.visible)
                                input.forceActiveFocus();
                        }
                        QQC2.Label {
                            text: fieldBox.modelData.name || fieldBox.modelData.id
                        }
                        QQC2.TextField {
                            id: input
                            Layout.fillWidth: true
                            visible: fieldBox.modelData.type !== "select"
                            echoMode: fieldBox.modelData.type === "password" ? TextInput.Password : TextInput.Normal
                            placeholderText: fieldBox.modelData.description || ""
                            text: fieldBox.modelData.default_value || ""
                            inputMethodHints: fieldBox.modelData.type === "2fa_code" ? Qt.ImhDigitsOnly
                                            : fieldBox.modelData.type === "phone_number" ? Qt.ImhDialableCharactersOnly
                                            : fieldBox.modelData.type === "email" ? Qt.ImhEmailCharactersOnly : Qt.ImhNone
                            onTextChanged: page.answers[fieldBox.modelData.id] = text
                            onAccepted: page.submitForm()
                        }
                        QQC2.ComboBox {
                            Layout.fillWidth: true
                            visible: fieldBox.modelData.type === "select"
                            model: fieldBox.modelData.options || []
                            textRole: "label"
                            valueRole: "value"
                            onCurrentValueChanged: page.answers[fieldBox.modelData.id] = currentValue
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Button {
                        text: qsTr("Back")
                        icon.name: "go-previous"
                        onClicked: page.client.cancelLogin()
                    }
                    Item { Layout.fillWidth: true }
                    QQC2.Button {
                        text: qsTr("Continue")
                        icon.name: "go-next"
                        enabled: !!page.client && !page.client.busy
                        onClicked: page.submitForm()
                    }
                }
            }

            // --- cookies from the network's website
            ColumnLayout {
                visible: page.stepType === "cookies"
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                Layout.maximumWidth: Kirigami.Units.gridUnit * 28
                spacing: Kirigami.Units.largeSpacing

                // in a window of the app's own: nothing to copy
                QQC2.Button {
                    Layout.alignment: Qt.AlignHCenter
                    visible: !!page.client && page.client.webLoginAvailable
                    enabled: !!page.client && !page.client.busy
                    highlighted: true
                    icon.name: page.client && page.client.webLoginOpen ? "window-close" : "internet-web-browser"
                    icon.color: "transparent"
                    text: page.client && page.client.webLoginOpen ? qsTr("Close the login window") : qsTr("Log in on the website")
                    onClicked: page.client.webLoginOpen ? page.client.closeWebLogin() : page.client.openWebLogin()
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: !!page.client && page.client.webLoginAvailable
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    opacity: 0.75
                    font: Kirigami.Theme.smallFont
                    text: page.client && page.client.webLoginOpen
                          ? qsTr("Log in in the window that opened; it closes by itself when done.")
                          : qsTr("Opens the network's own page in a separate window. Kmessaging takes only the cookies of that session, not the password; your browser is not touched.")
                }
                QQC2.CheckBox {
                    id: byHand
                    visible: !!page.client && page.client.webLoginAvailable
                    text: qsTr("Copy the cookies from my browser by hand instead")
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    visible: page.cookiesByHand
                    wrapMode: Text.WordWrap
                    textFormat: Text.StyledText
                    onLinkActivated: link => Qt.openUrlExternally(link)
                    readonly property string site: page.step.cookies ? page.step.cookies.url || "" : ""
                    text: qsTr("Log in with the session from your browser. Nothing is typed here but what you copy from that one page.<br><br>"
                               + "1. Open a <b>private window</b> (Ctrl+Shift+N in Chrome/Edge, Ctrl+Shift+P in Firefox) — a separate session that logging out elsewhere won't end.<br>"
                               + "2. Go to <a href=\"%1\">%1</a> and log in, with the two-factor code if asked.<br>"
                               + "3. Press <b>F12</b>, open the <b>Network</b> tab, and reload with F5.<br>"
                               + "4. Click the <b>Filter</b> box and type the site's name to bring its own request to the top.<br>"
                               + "5. Right-click that request → <b>Copy</b> → <b>Copy as cURL (bash)</b>. On Windows pick <i>bash</i>, not <i>cmd</i>.<br>"
                               + "6. Paste it below and log in. When your chats appear, just close the private window — don't press Log out on the site, or the session ends.")
                          .arg(site)
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: page.cookiesByHand
                    wrapMode: Text.WordWrap
                    opacity: 0.75
                    font: Kirigami.Theme.smallFont
                    text: {
                        const f = page.step.cookies && page.step.cookies.fields ? page.step.cookies.fields : [];
                        return qsTr("Needs the cookies %1. A cURL command holds them all; the Cookie header, a JSON object or name=value pairs separated by \";\" work too. These cookies open your account — keep them to yourself.")
                               .arg(f.map(x => x.id).join(", "));
                    }
                }
                QQC2.ScrollView {
                    Layout.fillWidth: true
                    visible: page.cookiesByHand
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 8
                    QQC2.TextArea {
                        id: cookies
                        wrapMode: TextEdit.WrapAnywhere
                        placeholderText: "curl 'https://…' -H 'cookie: …'"
                        font.family: "monospace"
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Button {
                        text: qsTr("Back")
                        icon.name: "go-previous"
                        onClicked: page.client.cancelLogin()
                    }
                    Item { Layout.fillWidth: true }
                    QQC2.Button {
                        text: qsTr("Log in")
                        icon.name: "go-next"
                        visible: page.cookiesByHand
                        enabled: !!page.client && !page.client.busy && cookies.text.trim().length > 0
                        onClicked: page.client.submitCookies(cookies.text)
                    }
                }
            }

            // --- a code to show (or scan), then wait
            ColumnLayout {
                visible: page.stepType === "display_and_wait"
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                spacing: Kirigami.Units.largeSpacing
                readonly property var shown: page.step.display_and_wait || ({})

                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    text: page.step.instructions || ""
                }
                Prison.Barcode {
                    Layout.alignment: Qt.AlignHCenter
                    visible: parent.shown.type === "qr"
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 14
                    Layout.preferredHeight: Layout.preferredWidth
                    barcodeType: Prison.Barcode.QRCode
                    content: parent.shown.data || ""
                }
                QQC2.Label {
                    Layout.alignment: Qt.AlignHCenter
                    visible: parent.shown.type === "emoji" || parent.shown.type === "code"
                    text: parent.shown.data || ""
                    font.pointSize: Kirigami.Theme.defaultFont.pointSize * 2.4
                    font.bold: true
                }
                QQC2.Button {
                    Layout.alignment: Qt.AlignHCenter
                    visible: page.code !== ""
                    highlighted: page.sameDevice
                    icon.name: "edit-copy"
                    text: page.sameDevice ? qsTr("Copy the code and open WhatsApp") : qsTr("Copy the code")
                    onClicked: {
                        Desktop.copyText(page.code);
                        if (page.sameDevice)
                            Desktop.whatsAppHere(true);
                    }
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: page.sameDevice
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    opacity: 0.75
                    font: Kirigami.Theme.smallFont
                    text: qsTr("In WhatsApp: Linked devices, Link a device, Link with phone number instead. The code shows there as a notification too; when a newer one comes, type that.")
                }
                QQC2.BusyIndicator {
                    Layout.alignment: Qt.AlignHCenter
                    running: parent.visible
                }
                QQC2.Button {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Cancel")
                    onClicked: page.client.cancelLogin()
                }
            }

            QQC2.BusyIndicator {
                Layout.alignment: Qt.AlignHCenter
                visible: page.client && page.client.busy && page.stepType !== "display_and_wait"
                running: visible
            }
            Kirigami.InlineMessage {
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                Layout.maximumWidth: Kirigami.Units.gridUnit * 26
                visible: page.client && page.client.lastError !== ""
                type: Kirigami.MessageType.Error
                text: page.client ? page.client.lastError : ""
            }
        }
    }
}
