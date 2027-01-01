import QtQuick
import QtQuick.Controls.Basic as B

B.TextArea {
    id: control

    // (not as high as the hint would be in several lines)
    implicitHeight: Math.max(contentHeight + topPadding + bottomPadding, implicitBackgroundHeight)
    topPadding: 12
    bottomPadding: 12
    leftPadding: 14
    rightPadding: 14
    placeholderTextColor: Qt.alpha(palette.text, 0.55)
    background: Rectangle {
        implicitWidth: 96
        implicitHeight: 48
        radius: 10
        color: control.palette.base
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus ? control.palette.highlight : Qt.alpha(control.palette.text, 0.3)
    }
}
