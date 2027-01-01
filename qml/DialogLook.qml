import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// A Kirigami dialog as Android's own look on a phone: well rounded, with a
// title no larger than it needs. Elsewhere it stays Kirigami's.
QtObject {
    id: look

    required property var dialog

    Component.onCompleted: {
        if (!Desktop.phone)
            return;
        dialog.background = surface.createObject(dialog.contentItem);
        // (a PromptDialog has its title in the content)
        if (dialog.header)
            dialog.header = title.createObject(dialog.contentItem);
    }

    property Component surface: Component {
        Rectangle {
            radius: Kirigami.Units.cornerRadius * 2
            // (a little lighter or darker than what it covers)
            Kirigami.Theme.colorSet: Kirigami.Theme.Window
            Kirigami.Theme.inherit: false
            color: Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(Kirigami.Theme.textColor, 0.05))
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
        }
    }
    property Component title: Component {
        QQC2.Control {
            topPadding: Kirigami.Units.smallSpacing
            bottomPadding: 0
            leftPadding: Kirigami.Units.cornerRadius * 1.5
            rightPadding: Kirigami.Units.smallSpacing
            contentItem: RowLayout {
                QQC2.Label {
                    Layout.fillWidth: true
                    text: look.dialog.title
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font.pointSize: Kirigami.Theme.defaultFont.pointSize * 1.1
                    font.weight: Font.DemiBold
                }
                QQC2.ToolButton {
                    icon.name: "window-close"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Close")
                    onClicked: look.dialog.reject()
                }
            }
        }
    }
}
