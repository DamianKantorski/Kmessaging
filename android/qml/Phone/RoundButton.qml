import QtQuick
import QtQuick.Controls.Material as M
import Kmessaging

M.RoundButton {
    focusPolicy: Qt.TabFocus
    // (a finger that stays is no mouse over it)
    hoverEnabled: false
    // (the word the keyboard still holds goes into its field: that keeps the
    // focus, and whoever is asked now would read it without)
    onPressed: Desktop.finishWord()
    icon.color: "transparent"
    M.Material.background: palette.button
    M.Material.foreground: palette.buttonText
}
