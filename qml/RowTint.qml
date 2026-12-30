import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami

// The background of a list's row whose text keeps its own colours when the row
// is chosen: a light tint. For Windows, where the highlight is a dark blue such
// text can't be read on; elsewhere the desktop's style draws the row.
Rectangle {
    required property QQC2.ItemDelegate row
    radius: Kirigami.Units.cornerRadius
    color: row.highlighted ? Qt.alpha(Kirigami.Theme.highlightColor, 0.25)
         : row.hovered || row.visualFocus ? Qt.alpha(Kirigami.Theme.textColor, 0.06) : "transparent"
}
