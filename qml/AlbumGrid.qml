import QtQuick
import org.kde.kirigami as Kirigami
import Kmessaging

// photos and videos sent together, as WhatsApp draws them: two columns, at
// most four tiles, the fourth saying how many more there are. A click opens
// that one in the viewer, which steps through the rest
Item {
    id: grid

    required property var message      // the album row (MessageGroups)
    property real maxWidth: Kirigami.Units.gridUnit * 18
    signal openRequested(var msg)

    readonly property var items: message.album ? message.album.items : []
    readonly property int shown: Math.min(items.length, 4)
    readonly property int more: items.length - shown
    readonly property real gap: 2
    readonly property real tile: Math.floor((Math.min(maxWidth, Kirigami.Units.gridUnit * 18) - gap) / 2)
    // three: two side by side and the third the width of both
    readonly property bool wideLast: shown === 3

    implicitWidth: tile * 2 + gap
    implicitHeight: shown <= 2 ? tile : tile * 2 + gap

    Repeater {
        model: grid.shown
        delegate: MediaBox {
            id: box
            required property int index
            readonly property bool wide: grid.wideLast && index === 2
            message: grid.items[index]
            x: wide ? 0 : (index % 2) * (grid.tile + grid.gap)
            y: Math.floor(index / 2) * (grid.tile + grid.gap)
            width: wide ? grid.tile * 2 + grid.gap : grid.tile
            height: grid.tile
            // the tile decides the size: only the picture's sharpness follows these
            maxWidth: grid.tile * 2 + grid.gap
            maxHeight: grid.tile * 2 + grid.gap
            onOpenRequested: msg => grid.openRequested(msg)

            // the fourth tile of a longer album: how many are behind it
            Rectangle {
                anchors.fill: parent
                visible: grid.more > 0 && box.index === 3
                color: Qt.rgba(0, 0, 0, 0.55)
                Text {
                    anchors.centerIn: parent
                    text: "+" + (grid.more + 1)
                    color: "white"
                    font.pixelSize: Math.round(grid.tile / 4)
                }
                // the click falls through to the tile beneath: its picture
                // opens, and the viewer goes on from there
            }
        }
    }
}
