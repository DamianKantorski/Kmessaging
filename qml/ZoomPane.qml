import QtQuick

// A picture that fills the pane and is made larger: with two fingers, a double
// tap, or the mouse wheel. Larger, it is dragged about; as it was, a sideways
// drag goes to the next one and one downwards away (when the pane may do so).
Item {
    id: pane

    property url source: ""
    // a GIF plays
    property bool moving: false
    // whether there is one before and after this, for the sideways drag
    property bool canBack: false
    property bool canForward: false
    property bool swipes: false
    // no more pixels than this a side: a phone's graphics memory; 0: all
    property int mostPixels: 0
    readonly property bool zoomed: zoom > 1.01
    property real zoom: 1
    readonly property real largest: 8

    // a tap where nothing else is meant by it
    signal tapped()
    signal stepped(int by)
    signal dismissed()

    clip: true
    onSourceChanged: reset()
    onWidthChanged: keepIn()
    onHeightChanged: keepIn()

    function reset() {
        back.stop();
        zoom = 1;
        picture.x = picture.y = 0;
    }
    // the point of the picture under `at` (the pane's) comes under `to`
    function zoomTo(value, at, to) {
        const z = Math.max(1, Math.min(largest, value));
        const px = (at.x - picture.x) / zoom, py = (at.y - picture.y) / zoom;
        zoom = z;
        picture.x = to.x - px * z;
        picture.y = to.y - py * z;
        keepIn();
    }
    // no edge of the picture comes into the pane that need not
    function keepIn() {
        picture.x = held(picture.x, width, shown.width);
        picture.y = held(picture.y, height, shown.height);
    }
    function held(pos, room, size) {
        // (the picture lies in the middle of an item as large as the pane)
        const edge = (room - size) / 2 * zoom, large = size * zoom;
        if (large <= room)
            return (room - room * zoom) / 2;
        return Math.max(room - large - edge, Math.min(-edge, pos));
    }

    readonly property size shown: {
        const p = moving ? gif : still;
        return p.status === Image.Ready && p.paintedWidth > 0 ? Qt.size(p.paintedWidth, p.paintedHeight) : Qt.size(width, height);
    }

    Item {
        id: picture
        width: pane.width
        height: pane.height
        transformOrigin: Item.TopLeft
        scale: pane.zoom

        Image {
            id: still
            anchors.fill: parent
            visible: !pane.moving
            source: pane.moving ? "" : pane.source
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            autoTransform: true
            sourceSize: pane.mostPixels > 0 ? Qt.size(pane.mostPixels, pane.mostPixels) : undefined
            // (a small one shows its pixels when it is made large)
            mipmap: true
        }
        AnimatedImage {
            id: gif
            anchors.fill: parent
            visible: pane.moving
            source: pane.moving ? pane.source : ""
            fillMode: Image.PreserveAspectFit
            cache: false
            playing: visible
        }
    }
    ParallelAnimation {
        id: back
        NumberAnimation { target: picture; property: "x"; to: 0; duration: Motion.ms(150); easing.type: Easing.OutCubic }
        NumberAnimation { target: picture; property: "y"; to: 0; duration: Motion.ms(150); easing.type: Easing.OutCubic }
    }

    PinchHandler {
        id: pinch
        target: null
        property real from: 1
        property point last
        onActiveChanged: {
            if (active) {
                back.stop();
                from = pane.zoom;
                last = centroid.position;
            } else if (!pane.zoomed) {
                pane.reset();
            }
        }
        function follow() {
            if (!active)
                return;
            pane.zoomTo(from * activeScale, last, centroid.position);
            last = centroid.position;
        }
        onActiveScaleChanged: follow()
        onCentroidChanged: follow()
    }
    DragHandler {
        id: drag
        target: null
        maximumPointCount: 1
        enabled: pane.zoomed || pane.swipes
        property point from
        onActiveChanged: {
            if (active) {
                back.stop();
                from = Qt.point(picture.x, picture.y);
                return;
            }
            if (pane.zoomed)
                return;
            const dx = picture.x, dy = picture.y, far = Math.min(pane.width, pane.height) * 0.2;
            if (Math.abs(dx) > far && (dx > 0 ? pane.canBack : pane.canForward)) {
                picture.x = 0;
                pane.stepped(dx > 0 ? -1 : 1);
            } else if (dy > far) {
                pane.dismissed();
            } else {
                back.start();
            }
        }
        onActiveTranslationChanged: {
            if (!active)
                return;
            const t = activeTranslation;
            if (pane.zoomed) {
                picture.x = from.x + t.x;
                picture.y = from.y + t.y;
                pane.keepIn();
            } else if (Math.abs(t.x) > Math.abs(t.y)) {
                // (held back where there is nothing that way)
                picture.x = t.x * ((t.x > 0 ? pane.canBack : pane.canForward) ? 1 : 0.25);
                picture.y = 0;
            } else {
                picture.x = 0;
                picture.y = Math.max(0, t.y);
            }
        }
    }
    WheelHandler {
        target: null
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: event => pane.zoomTo(pane.zoom * Math.pow(1.2, event.angleDelta.y / 120), point.position, point.position)
    }
    TapHandler {
        exclusiveSignals: TapHandler.SingleTap | TapHandler.DoubleTap
        onSingleTapped: if (!pane.zoomed) pane.tapped()
        onDoubleTapped: point_ => {
            if (pane.zoomed)
                pane.reset();
            else
                pane.zoomTo(2.5, point_.position, point_.position);
        }
    }
}
