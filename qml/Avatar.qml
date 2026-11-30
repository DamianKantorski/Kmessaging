import QtQuick
import QtQuick.Window
import org.kde.kirigami as Kirigami
import WhatevrKde

Kirigami.Avatar {
    property string path: ""
    property bool group: false

    implicitWidth: Kirigami.Units.iconSizes.large
    implicitHeight: implicitWidth
    source: path ? Desktop.fileUrl(path).toString() : ""
    cache: true
    // Kirigami 6.32's own default here is broken (a JS block, not a size), so
    // every picture decoded at full resolution: 640x640 avatars, 1.6 MB each,
    // kept in the pixmap cache. Decode at the size we draw.
    sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio), Math.ceil(height * Screen.devicePixelRatio))
}
