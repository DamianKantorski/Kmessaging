// A scroll bar drawn from plain rectangles. The desktop style paints its bar
// with QStyle into an image, again on every move: while a chat scrolls that is
// a repaint and a texture upload each frame, a third of the GUI thread at 4K.
import QtQuick
import QtQuick.Templates as T
import org.kde.kirigami as Kirigami

T.ScrollBar {
    id: bar

    readonly property bool wide: hovered || pressed

    implicitWidth: vertical ? Math.round(Kirigami.Units.gridUnit * 0.75) : 0
    implicitHeight: horizontal ? Math.round(Kirigami.Units.gridUnit * 0.75) : 0
    padding: 2
    hoverEnabled: true
    stepSize: 0.02
    minimumSize: vertical ? Kirigami.Units.gridUnit * 2 / Math.max(1, height)
                          : Kirigami.Units.gridUnit * 2 / Math.max(1, width)
    // decided a moment after the size settles: showing the bar can relayout
    // the view, which moves the size again (a binding loop while a window is
    // built with its chats already open)
    property bool needed: false
    function updateNeeded() { needed = size > 0 && size < 1 }
    onSizeChanged: Qt.callLater(updateNeeded)
    Component.onCompleted: updateNeeded()
    visible: needed && policy !== T.ScrollBar.AlwaysOff

    contentItem: Item {
        // a light edge around a dark handle (or the reverse in a dark
        // theme): it stays visible over any wallpaper
        Rectangle {
            id: edge
            readonly property real thick: (bar.wide ? Kirigami.Units.smallSpacing * 2 : Kirigami.Units.smallSpacing) + 2
            x: bar.vertical ? (bar.mirrored ? 0 : parent.width - width) : 0
            y: bar.horizontal ? parent.height - height : 0
            width: bar.vertical ? thick : parent.width
            height: bar.horizontal ? thick : parent.height
            radius: thick / 2
            color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.6)
            Behavior on width { enabled: bar.vertical; NumberAnimation { duration: Kirigami.Units.shortDuration } }
            Behavior on height { enabled: bar.horizontal; NumberAnimation { duration: Kirigami.Units.shortDuration } }
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: width / 2
                color: bar.pressed ? Kirigami.Theme.highlightColor
                                   : Qt.alpha(Kirigami.Theme.textColor, bar.wide ? 0.7 : 0.5)
            }
        }
    }

    background: Rectangle {
        color: Kirigami.Theme.textColor
        opacity: bar.wide ? 0.06 : 0
        radius: Kirigami.Units.cornerRadius
    }
}
