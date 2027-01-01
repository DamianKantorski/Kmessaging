import QtQuick
import QtQuick.Controls.Material as M
import QtQuick.Controls.Material.impl

// as in the system's settings: the words, wrapped, and the switch at the end
M.Switch {
    id: control

    focusPolicy: Qt.TabFocus
    horizontalPadding: 0
    spacing: 16
    indicator: SwitchIndicator {
        x: !control.text ? control.leftPadding + (control.availableWidth - width) / 2
         : control.mirrored ? control.leftPadding : control.width - width - control.rightPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        control: control
    }
    contentItem: Text {
        rightPadding: control.mirrored ? 0 : control.indicator.width + control.spacing
        leftPadding: control.mirrored ? control.indicator.width + control.spacing : 0
        text: control.text
        font: control.font
        color: control.palette.windowText
        opacity: control.enabled ? 1 : 0.5
        wrapMode: Text.Wrap
        verticalAlignment: Text.AlignVCenter
    }
}
