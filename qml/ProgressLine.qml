import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami

// A progress bar. The desktop's own, but on Windows 11 its style leaves nothing
// to be seen of one in Qt Quick, so there it is drawn here.
QQC2.ProgressBar {
    id: bar

    readonly property Component drawn: Rectangle {
        implicitHeight: 6
        radius: height / 2
        color: Qt.alpha(Kirigami.Theme.textColor, 0.15)
        Rectangle {
            // (how far isn't known: a paler one, all of it)
            width: bar.indeterminate ? parent.width : parent.width * bar.position
            height: parent.height
            radius: height / 2
            color: Kirigami.Theme.highlightColor
            opacity: bar.indeterminate || !bar.enabled ? 0.4 : 1
        }
    }
    Component.onCompleted: if (Qt.platform.os === "windows") background = drawn.createObject(bar)
}
