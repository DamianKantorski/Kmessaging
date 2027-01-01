import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// "Report a problem": what happened, all that goes with it to read first,
// then "Send" to the project's server, or a file for an issue on GitHub or an
// e-mail. Nothing goes without a click.
QQC2.ApplicationWindow {
    id: win

    title: qsTr("Report a problem")
    width: Kirigami.Units.gridUnit * (Desktop.phone ? 22 : 38)
    height: Kirigami.Units.gridUnit * (Desktop.phone ? 44 : 34)
    minimumWidth: Kirigami.Units.gridUnit * (Desktop.phone ? 15 : 34)
    minimumHeight: Kirigami.Units.gridUnit * 26
    // (Android gives a dialog the size it asks for, a window the whole screen)
    flags: Qt.platform.os === "android" ? Qt.Window : Qt.Dialog
    footer: KeyboardSpace {}
    header: PhoneBar {
        title: win.title
        onBack: win.close()
    }
    // (a phone's keyboard leaves room for what is written only)
    readonly property bool writing: Desktop.phone && Qt.inputMethod.visible
    color: Kirigami.Theme.backgroundColor

    property bool made: false
    // the file is for an e-mail, not for GitHub
    property bool byMail: false

    // the text is public on GitHub: how to reach the user goes only in the file
    readonly property string everything: description.text.trim()
        + (contact.text.trim() !== "" ? "\n\nContact: " + contact.text.trim() : "")
    onEverythingChanged: changed()

    function changed() {
        made = false;
        BugReport.forgetSent();
    }

    function start() {
        changed();
        BugReport.collect(logs.checked);
        show();
        raise();
        requestActivate();
        // (on a phone that would bring its keyboard up over the window)
        if (!Desktop.phone)
            description.forceActiveFocus();
    }

    function report(mail) {
        byMail = mail;
        BugReport.forgetSent();
        made = BugReport.makeFile(everything);
        if (!made)
            return;
        Desktop.showInFolder(BugReport.file);
        // (without a mail program the message below has the address)
        if (mail)
            BugReport.openMail(description.text);
        else
            BugReport.openIssue(description.text);
    }

    Shortcut { sequence: "Back"; onActivated: win.close() } // (a phone's)

    FileDialog {
        id: saveDialog
        title: qsTr("Save the report")
        fileMode: FileDialog.SaveFile
        currentFolder: Desktop.saveFolder()
        defaultSuffix: "txt"
        nameFilters: [qsTr("Text (*.txt)")]
        onAccepted: BugReport.saveReadable(win.everything, selectedFile)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        spacing: Kirigami.Units.largeSpacing

        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("What happened, and what did you do just before?")
        }
        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 7
            QQC2.TextArea {
                id: description
                wrapMode: TextEdit.Wrap
                Accessible.name: qsTr("Description of the problem")
                enabled: !BugReport.sending
            }
        }
        QQC2.TextField {
            id: contact
            Layout.fillWidth: true
            visible: BugReport.canSend
            enabled: !BugReport.sending
            placeholderText: qsTr("How to reach you, if you'd like an answer (optional)")
            Accessible.name: placeholderText
        }
        QQC2.Label {
            Layout.fillWidth: true
            visible: BugReport.canSend
            wrapMode: Text.Wrap
            font: Kirigami.Theme.smallFont
            opacity: 0.8
            text: qsTr("The report is sent encrypted: only the app's author can read it. The server that passes it on (at Cloudflare) sees your IP address.")
        }
        QQC2.Label {
            Layout.fillWidth: true
            visible: BugReport.canSeal && !BugReport.canSend
            wrapMode: Text.Wrap
            font: Kirigami.Theme.smallFont
            opacity: 0.8
            text: qsTr("On GitHub the description will be public, with the app's version and your system's name. An e-mail needs no account there; only the app's author gets it.")
        }
        QQC2.CheckBox {
            id: logs
            Layout.fillWidth: true
            checked: true
            text: qsTr("Add the logs of the app and of the bridge")
            enabled: !BugReport.sending
            onToggled: {
                win.changed();
                BugReport.collect(checked);
            }
        }
        QQC2.Label {
            visible: !win.writing
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font: Kirigami.Theme.smallFont
            opacity: 0.8
            text: qsTr("Phone numbers, ids, addresses and names are replaced with made-up ones, but something may slip through. This is all that goes in the file:")
        }
        Item { visible: win.writing; Layout.fillHeight: true }
        QQC2.ScrollView {
            visible: !win.writing
            Layout.fillWidth: true
            Layout.fillHeight: true
            // a list, not one text: the logs can have tens of thousands of lines
            ListView {
                id: preview
                clip: true
                model: BugReport.text.split("\n")
                Accessible.name: qsTr("Contents of the report")
                delegate: QQC2.Label {
                    required property string modelData
                    width: ListView.view.width
                    text: modelData
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                    font.family: "monospace"
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                }
            }
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: BugReport.error !== ""
            type: Kirigami.MessageType.Error
            text: qsTr("The report could not be saved: %1").arg(BugReport.error)
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: win.made && BugReport.error === ""
            type: Kirigami.MessageType.Positive
            text: (win.byMail ? qsTr("Attach this file to the message and send it to %1: %2. It is encrypted: only the app's author can open it.").arg(BugReport.address)
                              : qsTr("In the browser, drag this file into the issue and post it: %1. It is encrypted: only the app's author can open it.")).arg(BugReport.file)
            actions: [
                Kirigami.Action {
                    visible: win.byMail
                    text: qsTr("Copy the address")
                    icon.name: "edit-copy"
                    onTriggered: Desktop.copyText(BugReport.address)
                },
                Kirigami.Action {
                    text: qsTr("Show the file")
                    icon.name: "folder-open"
                    onTriggered: Desktop.showInFolder(BugReport.file)
                }
            ]
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: BugReport.sentId !== ""
            type: Kirigami.MessageType.Positive
            text: qsTr("Sent, thank you. The report's number: %1").arg(BugReport.sentId)
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: BugReport.sendError !== ""
            type: Kirigami.MessageType.Error
            text: qsTr("The report was not sent: %1. It can also go another way: on GitHub or by e-mail.").arg(BugReport.sendError)
        }
        RowLayout {
            Layout.fillWidth: true
            QQC2.Button {
                id: other
                visible: BugReport.canSend
                enabled: !BugReport.sending
                text: qsTr("Another way")
                icon.name: "overflow-menu"
                checkable: true
                checked: ways.visible
                onClicked: ways.popup(other, 0, -ways.height)
                QQC2.Menu {
                    id: ways
                    QQC2.MenuItem {
                        enabled: description.text.trim() !== ""
                        text: qsTr("Send by e-mail…")
                        icon.name: "mail-send"
                        onTriggered: win.report(true)
                    }
                    QQC2.MenuItem {
                        enabled: description.text.trim() !== ""
                        text: qsTr("Report on GitHub (public)…")
                        icon.name: "document-send"
                        onTriggered: win.report(false)
                    }
                    QQC2.MenuItem {
                        text: qsTr("Save to a file…")
                        icon.name: "document-save-as"
                        onTriggered: saveDialog.open()
                    }
                }
            }
            QQC2.Button {
                visible: !BugReport.canSend
                text: qsTr("Save to a file…")
                icon.name: "document-save-as"
                onClicked: saveDialog.open()
                QQC2.ToolTip.text: qsTr("Readable, not encrypted")
                QQC2.ToolTip.visible: hovered
            }
            Item { Layout.fillWidth: true }
            QQC2.Button {
                visible: BugReport.canSeal && !BugReport.canSend
                enabled: description.text.trim() !== ""
                text: qsTr("Send by e-mail…")
                icon.name: "mail-send"
                onClicked: win.report(true)
            }
            QQC2.Button {
                visible: BugReport.canSeal && !BugReport.canSend
                enabled: description.text.trim() !== ""
                highlighted: true
                text: qsTr("Report on GitHub…")
                icon.name: "document-send"
                onClicked: win.report(false)
            }
            QQC2.Button {
                visible: BugReport.canSend
                enabled: description.text.trim() !== "" && !BugReport.sending && BugReport.sentId === ""
                highlighted: true
                text: BugReport.sending ? qsTr("Sending…") : qsTr("Send")
                icon.name: "document-send"
                onClicked: BugReport.send(win.everything)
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
