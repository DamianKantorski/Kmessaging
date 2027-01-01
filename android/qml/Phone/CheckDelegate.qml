import QtQuick
import QtQuick.Controls.Material as M

// (a tap does not take the focus: the keyboard would go away, as it does not in Android's own apps)
M.CheckDelegate {
    focusPolicy: Qt.TabFocus
    // (the icons come light or dark, some in colours: not painted over)
    icon.color: "transparent"
    M.Material.foreground: palette.windowText
}
