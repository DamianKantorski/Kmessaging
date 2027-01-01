import QtQuick
import QtQuick.Templates as T

// (Material's own colour does not reach into a dialog: black on a dark skin)
T.Label {
    color: enabled ? palette.windowText : Qt.alpha(palette.windowText, 0.5)
    linkColor: palette.highlight
}
