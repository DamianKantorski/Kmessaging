import QtQuick
import Kmessaging

// A window's old look, over the new one it fades off: for another skin, whose
// colours would change everything at once. cover() takes the picture, uncover()
// lets it go.
Rectangle {
    id: look
    required property Window over
    property var ready: null
    // (all of the window, under a phone's bars too where it goes there: the
    // content stops short of them)
    parent: {
        let top = over.contentItem;
        while (top.parent)
            top = top.parent;
        return top;
    }
    anchors.fill: parent
    z: 9999
    visible: false

    // false: no picture to be had (and covered is not called)
    function cover(covered): bool {
        if (ready || !over.visible)
            return false;
        fade.stop();
        color = over.color;
        ready = covered;
        const asked = parent.grabToImage(got => {
            picture.source = got.url;
            picture.held = got;
            opacity = 1;
            visible = true;
            // (drawn before the colours change under it)
            drawn.frames = 0;
            drawn.start();
        });
        if (!asked)
            ready = null;
        return asked;
    }
    function uncover() {
        working.frames = 0;
        working.start();
    }

    Image {
        id: picture
        property var held: null
        anchors.fill: parent
        cache: false
    }
    FrameAnimation {
        id: drawn
        property int frames: 0
        onTriggered: {
            if (++frames < 2)
                return;
            stop();
            const covered = look.ready;
            look.ready = null;
            covered();
        }
    }
    // (the new colours are the work of the first frames after)
    FrameAnimation {
        id: working
        property int frames: 0
        onTriggered: {
            if (++frames < 3)
                return;
            stop();
            fade.restart();
        }
    }
    NumberAnimation {
        id: fade
        target: look
        property: "opacity"
        from: 1
        to: 0
        duration: Motion.ms(300)
        easing.type: Easing.InOutQuad
        onFinished: {
            look.visible = false;
            picture.source = "";
            picture.held = null;
        }
    }
    // nothing is touched through it
    MouseArea { anchors.fill: parent }
}
