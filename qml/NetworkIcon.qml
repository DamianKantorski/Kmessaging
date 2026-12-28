import QtQuick
import org.kde.kirigami as Kirigami
import Kmessaging

// A network's own mark (assets/networks), or for one without (the demo) its
// letter in a circle of its colour.
Item {
    id: root

    required property string service
    property string label: ""

    implicitWidth: Kirigami.Units.iconSizes.smallMedium
    implicitHeight: implicitWidth

    Image {
        id: mark
        anchors.fill: parent
        source: ["whatsapp", "telegram", "messenger", "instagram", "signal", "session", "linked"].indexOf(root.service) >= 0
                ? "qrc:/networks/" + root.service + ".svg" : ""
        sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio * Settings.uiScale),
                            Math.ceil(height * Screen.devicePixelRatio * Settings.uiScale))
    }
    Rectangle {
        visible: mark.status !== Image.Ready && root.service !== ""
        anchors.fill: parent
        radius: width / 2
        color: Messenger.colorOf(root.service)
        Text {
            anchors.centerIn: parent
            text: (root.label || root.service).charAt(0).toUpperCase()
            color: "white"
            font.bold: true
            font.pixelSize: parent.height * 0.5
        }
    }
}
