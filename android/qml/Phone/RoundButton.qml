import QtQuick
import QtQuick.Controls.Material as M

M.RoundButton {
    focusPolicy: Qt.TabFocus
    icon.color: "transparent"
    M.Material.background: palette.button
    M.Material.foreground: palette.buttonText
}
