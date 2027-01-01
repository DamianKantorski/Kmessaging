import QtQuick
import org.kde.kirigami as Kirigami
import Kmessaging
import "Helpers.js" as H

// photos and videos sent together, as WhatsApp draws them: two columns, at
// most four tiles, the fourth saying how many more there are. A click opens
// that one in the viewer, which steps through the rest
Item {
    id: grid
    property bool keeps: false
    // (the boxes see to theirs; those past the fourth have none)
    readonly property var beyond: keeps ? items.slice(shown).map(i => ({id: i.id, path: H.forGallery(i, Settings.galleryFrom)})).filter(f => f.path) : []
    onBeyondChanged: beyond.forEach(f => Desktop.keepInGallery(f.id, f.path))

    required property var message      // the album row (MessageGroups)
    property real maxWidth: Kirigami.Units.gridUnit * 18
    signal openRequested(var msg)

    // the item under a point of the grid (its own coordinates), or null:
    // what a right click on the bubble is about
    function itemAt(px, py) {
        for (let i = 0; i < tiles.count; ++i) {
            const t = tiles.itemAt(i);
            if (t && px >= t.x && px < t.x + t.width && py >= t.y && py < t.y + t.height)
                return items[i];
        }
        return null;
    }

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
        id: tiles
        model: grid.shown
        delegate: MediaBox {
            id: box
            required property int index
            readonly property bool wide: grid.wideLast && index === 2
            message: grid.items[index]
            keeps: grid.keeps
            tile: true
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

            // this one's own reactions (the bubble's chips add up all of them)
            Rectangle {
                readonly property var counts: box.message.reaction_counts || []
                visible: counts.length > 0
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.margins: Kirigami.Units.smallSpacing
                width: chips.implicitWidth + Kirigami.Units.smallSpacing * 2
                height: chips.implicitHeight + 2
                radius: height / 2
                color: Qt.rgba(0, 0, 0, 0.55)
                Text {
                    id: chips
                    anchors.centerIn: parent
                    color: "white"
                    text: parent.counts.map(r => r.emoji + (r.count > 1 ? " " + r.count : "")).join(" ")
                }
            }
        }
    }
}
