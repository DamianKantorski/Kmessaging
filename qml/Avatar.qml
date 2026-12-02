import QtQuick
import QtQuick.Window
import org.kde.kirigami as Kirigami
import WhatevrKde

// A round picture, or initials on a colour picked from the name when there is
// no picture (or a group icon for a group without one).
//
// Our own rather than Kirigami.Avatar: Kirigami 6.0 dropped Avatar and only a
// later 6.x brought it back, so it is missing on Debian 13 (KF 6.13). Kirigami
// 6.32's also decoded every picture at full size (640x640, 1.6 MB each).
Item {
    id: avatar

    property string path: ""
    property string name: ""
    property bool group: false

    implicitWidth: Kirigami.Units.iconSizes.large
    implicitHeight: implicitWidth

    readonly property bool hasPicture: picture.status === Image.Ready
    // the first letters of the first two words, digits and + skipped for phone numbers
    readonly property string initials: {
        const words = name.replace(/[^\p{L}\s]/gu, " ").trim().split(/\s+/).filter(w => w.length);
        return words.slice(0, 2).map(w => Array.from(w)[0].toUpperCase()).join("");
    }
    readonly property color tint: {
        let h = 0;
        for (let i = 0; i < name.length; ++i)
            h = (h * 31 + name.charCodeAt(i)) | 0;
        return Qt.hsla((Math.abs(h) % 360) / 360, 0.45, 0.55, 1);
    }

    Rectangle {
        anchors.fill: parent
        visible: !avatar.hasPicture
        radius: width / 2
        color: avatar.tint

        QQC2Label {
            anchors.centerIn: parent
            visible: avatar.initials !== "" && !avatar.group
            text: avatar.initials
            color: "white"
            font.pixelSize: Math.max(8, avatar.height * 0.38)
            font.weight: Font.DemiBold
        }
        Kirigami.Icon {
            anchors.centerIn: parent
            width: parent.width * 0.6
            height: width
            visible: avatar.group || avatar.initials === ""
            source: avatar.group ? "group" : "user"
            color: "white"
            isMask: true
        }
    }

    Kirigami.ShadowedImage {
        id: picture
        anchors.fill: parent
        visible: avatar.hasPicture
        radius: width / 2
        color: "transparent"
        source: avatar.path ? Desktop.fileUrl(avatar.path) : ""
        asynchronous: true
        fillMode: Image.PreserveAspectCrop
        // decoded at the size it is drawn, not the file's own
        sourceSize: Qt.size(Math.ceil(avatar.width * Screen.devicePixelRatio), Math.ceil(avatar.height * Screen.devicePixelRatio))
    }

    // a plain Text: a QQC2 Label per avatar would load the style for each
    component QQC2Label: Text {}
}
