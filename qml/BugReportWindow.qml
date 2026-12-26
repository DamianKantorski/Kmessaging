import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// "Report a problem": what happened, all that goes with it to read first,
// then a file for the issue on GitHub. Nothing is sent from here.
QQC2.ApplicationWindow {
    id: win

    title: qsTr("Report a problem")
    width: Kirigami.Units.gridUnit * 38
    height: Kirigami.Units.gridUnit * 34
    minimumWidth: Kirigami.Units.gridUnit * 26
    minimumHeight: Kirigami.Units.gridUnit * 26
    flags: Qt.Dialog
    color: Kirigami.Theme.backgroundColor

    property bool made: false

    function start() {
        made = false;
        BugReport.collect(logs.checked);
        show();
        raise();
        requestActivate();
        description.forceActiveFocus();
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Save the report")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "txt"
        nameFilters: [qsTr("Text (*.txt)")]
        onAccepted: BugReport.saveReadable(description.text, selectedFile)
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
                onTextChanged: win.made = false
            }
        }
        QQC2.Label {
            Layout.fillWidth: true
            visible: BugReport.canSeal
            wrapMode: Text.Wrap
            font: Kirigami.Theme.smallFont
            opacity: 0.8
            text: qsTr("The description will be public on GitHub, with the app's version and your system's name.")
        }
        QQC2.CheckBox {
            id: logs
            Layout.fillWidth: true
            checked: true
            text: qsTr("Add the logs of the app and of the bridge")
            onToggled: {
                win.made = false;
                BugReport.collect(checked);
            }
        }
        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font: Kirigami.Theme.smallFont
            opacity: 0.8
            text: qsTr("Phone numbers, ids, addresses and names are replaced with made-up ones, but something may slip through. This is all that goes in the file:")
        }
        QQC2.ScrollView {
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
            text: qsTr("In the browser, drag this file into the issue and post it: %1. It is encrypted: only the app's author can open it.").arg(BugReport.file)
            actions: Kirigami.Action {
                text: qsTr("Show the file")
                icon.name: "folder-open"
                onTriggered: Desktop.showInFolder(BugReport.file)
            }
        }
        RowLayout {
            Layout.fillWidth: true
            QQC2.Button {
                text: qsTr("Save to a file…")
                icon.name: "document-save-as"
                onClicked: saveDialog.open()
                QQC2.ToolTip.text: qsTr("Readable, not encrypted")
                QQC2.ToolTip.visible: hovered
            }
            Item { Layout.fillWidth: true }
            QQC2.Button {
                visible: BugReport.canSeal
                enabled: description.text.trim() !== ""
                highlighted: true
                text: qsTr("Report on GitHub…")
                icon.name: "document-send"
                onClicked: {
                    win.made = BugReport.makeFile(description.text);
                    if (win.made) {
                        BugReport.openIssue(description.text);
                        Desktop.showInFolder(BugReport.file);
                    }
                }
            }
            QQC2.Button {
                text: qsTr("Close")
                icon.name: "dialog-close"
                onClicked: win.close()
            }
        }
    }
}
