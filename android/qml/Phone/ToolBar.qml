import QtQuick
import QtQuick.Controls.Material as M

M.ToolBar {
    id: control

    leftPadding: 8
    rightPadding: 4

    background: Rectangle {
        implicitHeight: 56
        color: control.palette.window
    }
}
