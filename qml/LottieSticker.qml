import QtQuick
import Qt.labs.lottieqt
import Kmessaging

// a Lottie sticker (Telegram's .tgs), looped; MediaBox loads it only while
// the sticker is on screen, so a closed or scrolled-away one costs nothing.
// once: played one time and left on its last frame (an animated emoji,
// replayed by a click); an effect is gone when it ends (finished)
Item {
    id: root
    property string path: ""
    property bool once: false
    readonly property bool playing: anim.status === LottieAnimation.Ready
    signal finished()

    function replay() {
        anim.gotoAndPlay(0);
    }

    LottieAnimation {
        id: anim
        // the animation takes its own size (512 px for a sticker) once
        // loaded; scaled down to the box here
        readonly property real k: width > 0 && height > 0 ? Math.min(root.width / width, root.height / height) : 1
        transformOrigin: Item.TopLeft
        scale: k
        x: (root.width - width * k) / 2
        y: (root.height - height * k) / 2
        source: root.path ? Stickers.lottieUrl(root.path) : ""
        loops: root.once ? 1 : LottieAnimation.Infinite
        autoPlay: true
        quality: LottieAnimation.MediumQuality
        onFinished: root.finished()
    }
}
