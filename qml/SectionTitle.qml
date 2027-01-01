import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// The name of a section of the settings. On a phone, where what belongs
// together lies on a card (SettingsWindow, cards), it stands small above it.
Kirigami.Heading {
    id: title

    // not the first of its page: room before it
    property bool follows: false
    readonly property bool sectionPart: true

    level: 4
    color: Desktop.phone ? Qt.alpha(Kirigami.Theme.textColor, 0.7) : Kirigami.Theme.textColor
    Layout.topMargin: !follows ? 0 : Desktop.phone ? Kirigami.Units.gridUnit * 2 : Kirigami.Units.largeSpacing
    Binding {
        target: title
        property: "font.pointSize"
        when: Desktop.phone
        value: Kirigami.Theme.smallFont.pointSize
    }
    Binding {
        target: title
        property: "font.weight"
        when: Desktop.phone
        value: Font.DemiBold
    }
}
