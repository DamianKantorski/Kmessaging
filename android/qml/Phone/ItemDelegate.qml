import QtQuick
import QtQuick.Controls.Material as M
import Kmessaging

// (a tap does not take the focus: the keyboard would go away, as it does not in Android's own apps)
M.ItemDelegate {
    focusPolicy: Qt.TabFocus
    // (the word the keyboard still holds goes into its field: that keeps the
    // focus, and whoever is asked now would read it without)
    onPressed: Desktop.finishWord()
    // (the icons come light or dark, some in colours: not painted over)
    icon.color: "transparent"
    M.Material.foreground: palette.windowText
}
