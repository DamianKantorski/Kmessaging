import QtQuick
import org.kde.kirigami as Kirigami
import Kmessaging

// A picture of an item falling to dust, blown to one side (shaders/dust.frag).
// The item itself is not seen meanwhile, until `showSource`; the picture is
// taken once, so the item may change behind it.
Item {
    id: dust

    required property Item source
    // what of it to take: beyond its edges too (a bubble's tail, its shadow)
    required property rect area
    // which way it blows: 1 right, -1 left
    property int direction: 1
    property int duration: 1900
    property bool showSource: false
    readonly property alias time: fall.time
    signal finished()

    // room for what flies off
    readonly property real ahead: Kirigami.Units.gridUnit * 13
    readonly property real above: Kirigami.Units.gridUnit * 8
    readonly property real around: Kirigami.Units.gridUnit * 2

    width: area.width
    height: area.height

    ShaderEffectSource {
        id: picture
        visible: false
        width: dust.area.width
        height: dust.area.height
        sourceItem: dust.source
        sourceRect: dust.area
        live: false
        hideSource: !dust.showSource
        readonly property real sharpness: Screen.devicePixelRatio * Settings.uiScale
        textureSize: Qt.size(Math.min(4096, Math.ceil(width * sharpness)), Math.min(4096, Math.ceil(height * sharpness)))
    }

    ShaderEffect {
        id: fall
        x: -shot.x
        y: -shot.y
        width: dust.area.width + dust.ahead + dust.around
        height: dust.area.height + dust.above + dust.around
        property var source: picture
        property real time: 0
        property real grain: 1.8
        property real seed: 0
        property vector2d wind: Qt.vector2d(dust.direction * Kirigami.Units.gridUnit * 7, -Kirigami.Units.gridUnit * 4)
        property vector2d size: Qt.vector2d(width, height)
        property vector4d shot: Qt.vector4d(dust.direction > 0 ? dust.around : dust.ahead, dust.above, dust.area.width, dust.area.height)
        fragmentShader: "qrc:/shaders/dust.frag.qsb"
        Component.onCompleted: seed = Math.floor(Math.random() * 90)
        // by the clock: Qt counts an animation's time in frames of the screen,
        // and where they are late (a phone, for which this is much to draw) or
        // more than it thinks, the dust fell slower or faster
        FrameAnimation {
            property real since: 0
            running: true
            onTriggered: {
                const now = Date.now();
                if (since === 0)
                    since = now;
                fall.time = Math.min(1, (now - since) / dust.duration);
                if (fall.time >= 1) {
                    running = false;
                    dust.finished();
                }
            }
        }
        // (on a phone's dense screen each pixel would be worked out nine times)
        layer.enabled: Desktop.phone && Screen.devicePixelRatio > 1.5
        layer.smooth: true
        layer.textureSize: Qt.size(Math.ceil(width * 1.5), Math.ceil(height * 1.5))
    }
}
