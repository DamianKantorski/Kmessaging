import QtQuick
import QtQuick.Controls.Material as M

M.RadioButton {
    id: control

    focusPolicy: Qt.TabFocus
    leftPadding: 0
    spacing: 12
    contentItem: Text {
        leftPadding: control.mirrored ? 0 : control.indicator.width + control.spacing
        rightPadding: control.mirrored ? control.indicator.width + control.spacing : 0
        text: control.text
        font: control.font
        color: control.palette.windowText
        opacity: control.enabled ? 1 : 0.5
        wrapMode: Text.Wrap
        verticalAlignment: Text.AlignVCenter
    }
}
