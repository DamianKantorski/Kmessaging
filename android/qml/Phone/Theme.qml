// Kirigami's colours on Android, where it has no theme but a fixed light one:
// the app's palette (Skins: the skin's, or Breeze light or dark as the phone
// is). Kirigami finds it by its place, styles/<Qt Quick Controls' style>.
import QtQuick
import org.kde.kirigami as Kirigami
import Kmessaging

Kirigami.BasicThemeDefinition {
    id: theme

    // (as large as the system's text, and as that is changed)
    defaultFont: Qt.font({family: Application.font.family, pointSize: Settings.basePointSize})
    smallFont: Qt.font({family: Application.font.family, pointSize: Settings.basePointSize * 0.85})

    // All at once: each colour that changes has Kirigami go through everything
    // there is, and a skin changes forty of them
    function take() {
        const dark = colors.window.hslLightness < 0.5;
        Skins.hush(theme, true);
        textColor = colors.windowText;
        disabledTextColor = faded.windowText;
        highlightColor = colors.highlight;
        highlightedTextColor = colors.highlightedText;
        backgroundColor = colors.window;
        alternateBackgroundColor = colors.alternateBase;
        activeTextColor = colors.highlight;
        activeBackgroundColor = Qt.alpha(colors.highlight, 0.3);
        linkColor = colors.highlight;
        linkBackgroundColor = Qt.alpha(colors.highlight, 0.3);
        hoverColor = colors.highlight;
        focusColor = colors.highlight;
        negativeTextColor = "#da4453";
        negativeBackgroundColor = dark ? "#4d1f24" : "#f5dddf";
        neutralTextColor = "#f67400";
        neutralBackgroundColor = dark ? "#53330f" : "#fbe1d2";
        positiveTextColor = "#27ae60";
        positiveBackgroundColor = dark ? "#17472a" : "#adf6ca";

        buttonTextColor = colors.buttonText;
        buttonBackgroundColor = colors.button;
        buttonAlternateBackgroundColor = colors.alternateBase;
        buttonHoverColor = colors.highlight;
        buttonFocusColor = colors.highlight;

        viewTextColor = colors.text;
        viewBackgroundColor = colors.base;
        viewAlternateBackgroundColor = colors.alternateBase;
        viewHoverColor = colors.highlight;
        viewFocusColor = colors.highlight;

        selectionTextColor = colors.highlightedText;
        selectionBackgroundColor = colors.highlight;
        selectionAlternateBackgroundColor = Qt.darker(colors.highlight, 1.05);
        selectionHoverColor = colors.highlight;
        selectionFocusColor = colors.highlight;

        tooltipTextColor = colors.text;
        tooltipBackgroundColor = colors.base;
        tooltipAlternateBackgroundColor = colors.alternateBase;
        tooltipHoverColor = colors.highlight;
        tooltipFocusColor = colors.highlight;

        complementaryTextColor = colors.text;
        complementaryBackgroundColor = colors.base;
        complementaryAlternateBackgroundColor = colors.alternateBase;
        complementaryHoverColor = colors.highlight;
        complementaryFocusColor = colors.highlight;

        headerTextColor = colors.windowText;
        headerBackgroundColor = colors.window;
        headerAlternateBackgroundColor = colors.alternateBase;
        headerHoverColor = colors.highlight;
        headerFocusColor = colors.highlight;
        Skins.hush(theme, false);
        theme.changed();
    }
    Component.onCompleted: take()

    property list<QtObject> parts: [
        SystemPalette { id: colors; colorGroup: SystemPalette.Active },
        SystemPalette { id: faded; colorGroup: SystemPalette.Disabled },
        Connections {
            target: Skins
            function onPainted() { theme.take() }
        }
    ]
}
