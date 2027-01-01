import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// The bar over a window on a phone, where it has no frame: an arrow back, what
// it is, and the window's own buttons. Nothing on a computer.
QQC2.ToolBar {
    id: bar

    property string title
    property string backIcon: "go-previous"
    default property alias buttons: row.data
    signal back()

    visible: Desktop.phone
    height: visible ? implicitHeight : 0
    contentItem: RowLayout {
        id: row
        QQC2.ToolButton {
            icon.name: bar.backIcon
            display: QQC2.AbstractButton.IconOnly
            text: qsTr("Back")
            onClicked: bar.back()
        }
        Kirigami.Heading {
            Layout.fillWidth: true
            level: 2
            elide: Text.ElideRight
            textFormat: Text.PlainText
            text: bar.title
        }
    }
}
