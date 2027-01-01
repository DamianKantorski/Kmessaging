import QtQuick
import QtQuick.Controls.Material as M

// (a tap does not take the focus: the keyboard would go away, as it does not in Android's own apps)
M.ToolButton {
    focusPolicy: Qt.TabFocus
    // (the icons come light or dark, some in colours: not painted over)
    icon.color: "transparent"
    opacity: enabled ? 1 : 0.4
}
