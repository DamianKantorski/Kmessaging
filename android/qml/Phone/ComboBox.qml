import QtQuick
import QtQuick.Controls.Material as M

M.ComboBox {
    id: control

    focusPolicy: Qt.TabFocus
    topInset: 2
    bottomInset: 2
    leftPadding: control.mirrored ? 40 : 14
    rightPadding: control.mirrored ? 14 : 40
    // (as wide as the longest entry, where there is room)
    implicitContentWidthPolicy: M.ComboBox.WidestText
    contentItem: Text {
        text: control.displayText
        font: control.font
        color: control.palette.text
        opacity: control.enabled ? 1 : 0.5
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        implicitWidth: 96
        implicitHeight: 44
        radius: 10
        color: control.palette.base
        border.width: control.visualFocus || control.down ? 2 : 1
        border.color: control.visualFocus || control.down ? control.palette.highlight : Qt.alpha(control.palette.text, 0.3)
    }
}
