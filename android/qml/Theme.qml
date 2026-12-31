// Kirigami's colours on Android, where it has no theme but a fixed light one:
// the app's palette (Skins: the skin's, or Breeze light or dark as the phone
// is). Kirigami finds it by its place, styles/<Qt Quick Controls' style>.
import QtQuick
import org.kde.kirigami as Kirigami

Kirigami.BasicThemeDefinition {
    id: theme

    readonly property bool dark: colors.window.hslLightness < 0.5

    textColor: colors.windowText
    disabledTextColor: faded.windowText
    highlightColor: colors.highlight
    highlightedTextColor: colors.highlightedText
    backgroundColor: colors.window
    alternateBackgroundColor: colors.alternateBase
    activeTextColor: colors.highlight
    activeBackgroundColor: Qt.alpha(colors.highlight, 0.3)
    linkColor: colors.highlight
    linkBackgroundColor: Qt.alpha(colors.highlight, 0.3)
    hoverColor: colors.highlight
    focusColor: colors.highlight
    negativeTextColor: "#da4453"
    negativeBackgroundColor: dark ? "#4d1f24" : "#f5dddf"
    neutralTextColor: "#f67400"
    neutralBackgroundColor: dark ? "#53330f" : "#fbe1d2"
    positiveTextColor: "#27ae60"
    positiveBackgroundColor: dark ? "#17472a" : "#adf6ca"

    buttonTextColor: colors.buttonText
    buttonBackgroundColor: colors.button
    buttonAlternateBackgroundColor: colors.alternateBase
    buttonHoverColor: colors.highlight
    buttonFocusColor: colors.highlight

    viewTextColor: colors.text
    viewBackgroundColor: colors.base
    viewAlternateBackgroundColor: colors.alternateBase
    viewHoverColor: colors.highlight
    viewFocusColor: colors.highlight

    selectionTextColor: colors.highlightedText
    selectionBackgroundColor: colors.highlight
    selectionAlternateBackgroundColor: Qt.darker(colors.highlight, 1.05)
    selectionHoverColor: colors.highlight
    selectionFocusColor: colors.highlight

    tooltipTextColor: colors.text
    tooltipBackgroundColor: colors.base
    tooltipAlternateBackgroundColor: colors.alternateBase
    tooltipHoverColor: colors.highlight
    tooltipFocusColor: colors.highlight

    complementaryTextColor: colors.text
    complementaryBackgroundColor: colors.base
    complementaryAlternateBackgroundColor: colors.alternateBase
    complementaryHoverColor: colors.highlight
    complementaryFocusColor: colors.highlight

    headerTextColor: colors.windowText
    headerBackgroundColor: colors.window
    headerAlternateBackgroundColor: colors.alternateBase
    headerHoverColor: colors.highlight
    headerFocusColor: colors.highlight

    property list<QtObject> parts: [
        SystemPalette { id: colors; colorGroup: SystemPalette.Active },
        SystemPalette { id: faded; colorGroup: SystemPalette.Disabled }
    ]
}
