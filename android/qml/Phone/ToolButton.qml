import QtQuick
import QtQuick.Controls.Material as M
import Kmessaging

// (a tap does not take the focus: the keyboard would go away, as it does not in Android's own apps)
M.ToolButton {
    focusPolicy: Qt.TabFocus
    // (a finger that stays is no mouse over it)
    hoverEnabled: false
    // (the word the keyboard still holds goes into its field: that keeps the
    // focus, and whoever is asked now would read it without)
    onPressed: Desktop.finishWord()
    // (the icons come light or dark, some in colours: not painted over)
    icon.color: "transparent"
    opacity: enabled ? 1 : 0.4
}
