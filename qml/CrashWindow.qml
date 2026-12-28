import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// After a crash (src/crashwatch.h): that it happened, and a report of it. In
// a process of its own right after, or in the app when it is started again.
QQC2.ApplicationWindow {
    id: win

    title: "Kmessaging"
    visible: true
    width: Kirigami.Units.gridUnit * 32
    height: content.implicitHeight + Kirigami.Units.gridUnit * 2
    minimumWidth: Kirigami.Units.gridUnit * 26
    minimumHeight: content.implicitHeight + Kirigami.Units.gridUnit * 2
    color: Kirigami.Theme.backgroundColor

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: Kirigami.Units.gridUnit
        spacing: Kirigami.Units.largeSpacing

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.gridUnit
            Kirigami.Icon {
                source: "dialog-warning"
                Layout.preferredWidth: Kirigami.Units.iconSizes.large
                Layout.preferredHeight: Kirigami.Units.iconSizes.large
                Layout.alignment: Qt.AlignTop
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.largeSpacing
                Kirigami.Heading {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: CrashReport.alone ? qsTr("Kmessaging has stopped working") : qsTr("Kmessaging stopped working the last time")
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: CrashReport.inBridge
                          ? qsTr("The part that connects to WhatsApp, Messenger, Instagram and Signal ran into an error it could not go on from, and the whole app closed with it.")
                          : qsTr("The app ran into an error it could not go on from.")
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Your accounts and saved messages stay where they were. Check whether the last message you were sending went out.")
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    opacity: 0.8
                    text: qsTr("A report with the logs helps to fix it. You see what is in it first, and nothing goes without your click.")
                }
            }
        }

        QQC2.Button {
            id: details
            flat: true
            checkable: true
            text: qsTr("Technical details")
            icon.name: checked ? "arrow-up" : "arrow-down"
        }
        QQC2.ScrollView {
            visible: details.checked
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 12
            QQC2.TextArea {
                readOnly: true
                text: CrashReport.text
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.WrapAnywhere
                font.family: "monospace"
                font.pointSize: Kirigami.Theme.smallFont.pointSize
                Accessible.name: details.text
            }
        }
        Item {
            visible: !details.checked
            Layout.fillHeight: true
        }

        RowLayout {
            Layout.fillWidth: true
            QQC2.Button {
                text: qsTr("Report the problem…")
                icon.name: "tools-report-bug"
                onClicked: {
                    report.active = true;
                    report.item.start();
                }
            }
            Item { Layout.fillWidth: true }
            QQC2.Button {
                text: qsTr("Close")
                icon.name: "dialog-close"
                onClicked: win.close()
            }
            QQC2.Button {
                visible: CrashReport.alone
                highlighted: true
                text: qsTr("Start again")
                icon.name: "view-refresh"
                onClicked: CrashReport.startAgain()
            }
        }
    }

    Loader {
        id: report
        active: false
        visible: false
        sourceComponent: BugReportWindow { }
    }
}
