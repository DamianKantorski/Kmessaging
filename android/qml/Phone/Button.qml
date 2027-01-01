import QtQuick
import QtQuick.Controls.impl
import QtQuick.Controls.Material.impl
import QtQuick.Templates as T
import Kmessaging

// Material 3's tonal button: the accent's tint, or the accent itself
T.Button {
    id: control

    readonly property color base: highlighted || checked ? palette.highlight
                                : flat ? "transparent" : Qt.tint(palette.window, Qt.alpha(palette.highlight, 0.18))

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset, implicitContentHeight + topPadding + bottomPadding)
    focusPolicy: Qt.TabFocus
    // (the word the keyboard still holds goes into its field: that keeps the
    // focus, and whoever is asked now would read it without)
    onPressed: Desktop.finishWord()
    topInset: 4
    bottomInset: 4
    verticalPadding: 12
    horizontalPadding: display === T.AbstractButton.IconOnly || text === "" ? 12 : flat ? 12 : 18
    spacing: 8
    icon.width: 20
    icon.height: 20
    // (the icons come light or dark; on the accent they take its text's colour)
    icon.color: highlighted || checked ? palette.highlightedText : "transparent"

    contentItem: IconLabel {
        spacing: control.spacing
        mirrored: control.mirrored
        display: control.display
        icon: control.icon
        text: control.text
        font: control.font
        opacity: control.enabled ? 1 : 0.4
        color: control.highlighted || control.checked ? control.palette.highlightedText : control.palette.buttonText
    }
    background: Rectangle {
        implicitWidth: 48
        implicitHeight: 40
        radius: height / 2
        opacity: control.enabled ? 1 : 0.5
        color: control.base
        Ripple {
            clip: true
            clipRadius: parent.radius
            width: parent.width
            height: parent.height
            pressed: control.pressed
            anchor: control
            active: control.enabled && (control.down || control.visualFocus)
            color: Qt.alpha(control.palette.buttonText, 0.14)
        }
    }
}
