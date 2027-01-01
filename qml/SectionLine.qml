import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// Under a SectionTitle: a line; on a phone the room down to the first row of
// the card below
Item {
    readonly property bool sectionPart: true
    Layout.fillWidth: true
    implicitHeight: Desktop.phone ? Math.round(Kirigami.Units.gridUnit * 1.1) : line.implicitHeight
    Kirigami.Separator {
        id: line
        visible: !Desktop.phone
        anchors { left: parent.left; right: parent.right; top: parent.top }
    }
}
