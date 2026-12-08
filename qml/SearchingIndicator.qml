import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// a turning gear with a line of text, while a search is under way
RowLayout {
    id: indicator
    property alias text: label.text
    property bool running: visible
    spacing: Kirigami.Units.smallSpacing

    Kirigami.Icon {
        Layout.preferredWidth: Kirigami.Units.iconSizes.small
        Layout.preferredHeight: Kirigami.Units.iconSizes.small
        source: "configure"
        RotationAnimator on rotation {
            from: 0
            to: 360
            duration: 1600
            loops: Animation.Infinite
            running: indicator.running
        }
    }
    QQC2.Label {
        id: label
        Layout.fillWidth: true
        elide: Text.ElideRight
        color: Qt.alpha(Kirigami.Theme.textColor, 0.7)
    }
}
