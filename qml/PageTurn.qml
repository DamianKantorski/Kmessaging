import QtQuick
import Kmessaging

// One page giving way to another in the same place (a StackLayout's): the old
// one fades as it moves off a little, the new one comes after it from the other
// side. Pictures of the two move, not they themselves: each text in them would
// be told of each move. Over the pages, as large as they are.
Item {
    id: turn
    // how far they move, in pixels
    property real aside: 0
    property real down: 0
    property real at: 1
    property Item before: null
    property Item after: null
    readonly property bool running: waiting.running || move.running
    clip: true
    visible: running

    // the StackLayout and the page it is to show, until it does
    property var stack: null
    property int next: -1
    function settle() {
        if (stack)
            stack.currentIndex = next;
        stack = null;
    }

    // way: above 0 for a page that is further on, below for one before. The
    // picture of the old one is taken while it is still the one shown: hidden,
    // the style's own sliders and buttons are not drawn any more
    property int direction: 1
    function play(pages, index, way) {
        settle();
        move.stop();
        waiting.stop();
        const from = pages.itemAt(pages.currentIndex);
        if (!Motion.on || GraphicsInfo.api === GraphicsInfo.Software || !from || index === pages.currentIndex || width <= 0) {
            pages.currentIndex = index;
            return;
        }
        direction = way < 0 ? -1 : 1;
        stack = pages;
        next = index;
        after = null;
        before = from;
        at = 0;
        old.scheduleUpdate();
        waiting.frames = 0;
        waiting.start();
    }
    onRunningChanged: if (!running) { settle(); before = null; after = null; }

    ShaderEffectSource {
        id: old
        width: turn.width
        height: turn.height
        x: -turn.aside * turn.direction * turn.at
        y: -turn.down * turn.direction * turn.at
        opacity: Math.max(0, 1 - turn.at * 2)
        live: false
        sourceItem: turn.before
        // (drawn twice, its text came out bolder for a moment)
        hideSource: turn.before !== null
    }
    ShaderEffectSource {
        width: turn.width
        height: turn.height
        x: turn.aside * turn.direction * (1 - turn.at)
        y: turn.down * turn.direction * (1 - turn.at)
        opacity: turn.at
        visible: turn.after !== null
        sourceItem: turn.after
        hideSource: turn.after !== null
    }
    // (a page made just now takes its time in the first frames: not in the move's)
    FrameAnimation {
        id: waiting
        property int frames: 0
        onTriggered: {
            ++frames;
            if (frames === 2) {
                const pages = turn.stack;
                if (!pages) {
                    stop();
                    return;
                }
                turn.settle();
                turn.after = pages.itemAt(pages.currentIndex);
            }
            if (frames < 5)
                return;
            move.start();
            stop();
        }
    }
    NumberAnimation {
        id: move
        target: turn
        property: "at"
        from: 0
        to: 1
        duration: Motion.ms(240)
        easing.type: Easing.OutCubic
    }
}
