import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging
import "Helpers.js" as H

// a picture, video, gif, round video or sticker inside a bubble
Item {
    id: box

    required property var message   // the MessageRow
    property real maxWidth: Kirigami.Units.gridUnit * 18
    property real maxHeight: Kirigami.Units.gridUnit * 20

    readonly property string kind: message.body_case
    // what came goes to the phone's gallery as well, as soon as it is here
    property bool keeps: false
    readonly property string toKeep: keeps && !isEmote ? H.forGallery(message, Settings.galleryFrom) : ""
    onToKeepChanged: if (toKeep) Desktop.keepInGallery(message.id, toKeep)
    Component.onCompleted: if (toKeep) Desktop.keepInGallery(message.id, toKeep)
    readonly property var media: H.mediaOf(message) || ({})
    readonly property bool isSticker: kind === "sticker"
    // Telegram's animated emoji: plays once, a click plays it again and an
    // effect over the chat, on both sides
    readonly property bool isEmoji: isSticker && !!message.sticker && !!message.sticker.animated_emoji
    // an emote (Emotes): as big as an emoji typed on its own, no bubble; a
    // click throws copies of it about, as Telegram's emoji do
    readonly property var emote: hasFile ? Emotes.shape(media.path, kind) : ({})
    readonly property bool isEmote: !!emote.width
    // its pixels to ours: a face, 128 high there, is as high as that emoji
    readonly property real emoteScale: isEmote ? Math.min(Settings.chatJumboPixelSize * 1.05 / 128, maxWidth / emote.width) : 1
    property bool bursting: false
    // the effect playing over the chat (a Lottie file), "" when none
    property string effectPath: ""
    readonly property bool effectRunning: effectPath !== "" || bursting
    // scrolled away or the window left: the effect goes with it
    onVisibleNowChanged: {
        if (!visibleNow) {
            effectPath = "";
            bursting = false;
        }
    }
    // a GIF file plays in the bubble itself, like a sticker
    readonly property bool gifFile: H.isGifFile(message)
    readonly property bool isVideo: H.isVideo(kind) && !gifFile
    readonly property bool hasFile: !!media.path
    // a sticker that is a Lottie or a WebM: its still picture under the animation
    readonly property bool playable: isSticker && !!message.sticker && !!message.sticker.animated && hasFile
    readonly property bool stillOnly: isVideo || (isSticker && !!media.mime && !media.mime.startsWith("image/"))
    // a video's still out of the file, where the network sent none, or not
    // even its size
    readonly property var still: isVideo && hasFile && (!media.thumbnail_path || !(media.width > 0 && media.height > 0))
                                 ? (VideoPosters.revision, VideoPosters.of(media.path)) : ({})
    readonly property string shownPath: stillOnly ? (media.thumbnail_path || still.path || "")
                                                  : (media.path || media.thumbnail_path || "")
    // the frames, once something plays them: the still picture then goes,
    // or it would show through a sticker's transparent parts
    readonly property bool animating: (lottieLoader.item && lottieLoader.item.playing) || animated.ready
    // what MovingPicture plays: the file, or (WebM) its converted copy
    readonly property string animUrl: gifFile ? (hasFile && visibleNow ? Desktop.fileUrl(media.path) : "")
                                      : stickerTick >= 0 && playable && !message.sticker.lottie && mayAnimate
                                      ? Stickers.animatedUrl(media.path) : ""
    // bumped when a conversion finishes, to ask again
    property int stickerTick: 0
    readonly property bool visibleNow: visible && Qt.application.state === Qt.ApplicationActive
    // stickers and emoji play only while seen, and only with Settings.animatedStickers
    readonly property bool mayAnimate: visibleNow && Settings.animatedStickers

    Connections {
        target: Stickers
        enabled: box.playable && !box.message.sticker.lottie && box.animUrl === ""
        function onChanged(path) {
            if (path === box.media.path)
                ++box.stickerTick;
        }
    }

    signal openRequested(var message)

    // one of an album: the grid gives the size, and the picture is cut to it
    property bool tile: false
    // (not every network says how large a picture is: then from its file)
    readonly property size sized: !tile && hasFile && !stillOnly && !(media.width > 0 && media.height > 0) ? Desktop.pictureSize(media.path) : Qt.size(0, 0)
    readonly property bool told: media.width > 0 && media.height > 0
    readonly property real naturalW: told ? media.width : still.width > 0 ? still.width : sized.width > 0 ? sized.width : Kirigami.Units.gridUnit * 16
    readonly property real naturalH: told ? media.height : still.height > 0 ? still.height : sized.height > 0 ? sized.height : Kirigami.Units.gridUnit * 12
    readonly property real scale_: isSticker ? Math.min(1, Kirigami.Units.gridUnit * (isEmoji ? 6 : 8) / Math.max(naturalW, naturalH))
                                             : Math.min(1, maxWidth / naturalW, maxHeight / naturalH)

    implicitWidth: isEmote ? emote.width * emoteScale : Math.max(Kirigami.Units.gridUnit * 6, naturalW * scale_)
    implicitHeight: isEmote ? emote.height * emoteScale : Math.max(Kirigami.Units.gridUnit * (isSticker ? 4 : kind === "image" ? 2.5 : 5), naturalH * scale_)

    Rectangle {
        id: picture
        anchors.fill: parent
        radius: box.kind === "video_note" ? width / 2 : Kirigami.Units.cornerRadius
        color: box.isSticker || box.isEmote ? "transparent" : Qt.rgba(0, 0, 0, 0.15)
        clip: true

        // where the file is drawn: over the box, and beyond it for an emote
        // in the middle of a sticker's emptiness
        Item {
            id: canvas
            anchors.centerIn: parent
            width: box.isEmote && box.emote.canvas > 0 ? box.emote.canvas * box.emoteScale : parent.width
            height: box.isEmote && box.emote.canvas > 0 ? width : parent.height
        }

        Image {
            id: img
            anchors.fill: canvas
            source: Desktop.thumbUrl(box.shownPath)
            visible: !box.animating
            // whole, whatever its shape (a screenshot, a panorama)
            fillMode: box.tile || box.kind === "video_note" ? Image.PreserveAspectCrop : Image.PreserveAspectFit
            asynchronous: true
            smooth: true
            sourceSize.width: Math.ceil(canvas.width * Screen.devicePixelRatio)
            sourceSize.height: Math.ceil(canvas.height * Screen.devicePixelRatio)
            // the thumbnail is tiny; let it be a blur until the real one lands
            opacity: status === Image.Ready ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Kirigami.Units.shortDuration } }
        }

        MovingPicture {
            id: animated
            anchors.fill: canvas
            visible: source.toString() !== ""
            // WhatsApp's animated WebP as it is; Telegram's WebM converted
            source: box.animUrl
            crop: box.gifFile && box.tile
            sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio), Math.ceil(height * Screen.devicePixelRatio))
            // only animated while somebody can see it
            playing: box.visibleNow
        }

        // Telegram's Lottie stickers (Qt Lottie); only while on screen. If the
        // module is missing the loader fails and the still picture stays
        Loader {
            id: lottieLoader
            anchors.fill: parent
            active: box.playable && box.message.sticker.lottie && box.mayAnimate && Stickers.lottiePlays
            source: "LottieSticker.qml"
            onLoaded: {
                item.once = box.isEmoji;
                item.path = Qt.binding(() => box.media.path);
            }
        }
    }

    // a click on an animated emoji (ours or the other side's, through
    // TDLib): the emoji plays again and the effect bursts over the chat
    Connections {
        target: Telegram
        enabled: box.isEmoji
        function onEmojiEffect(messageId, path) {
            if (messageId !== box.message.id)
                return;
            box.effectPath = "";
            box.effectPath = path;
            if (lottieLoader.item)
                lottieLoader.item.replay();
        }
    }
    Loader {
        id: effectLoader
        // drawn for an emoji on the right (ours): it sits at the effect's
        // right edge and the burst flies left; mirrored for the other side's
        readonly property real side: Math.max(box.width, box.height) * 3
        readonly property bool mine: !!box.message.from_me
        z: 10
        width: side
        height: side
        x: mine ? box.width - side + box.width * 0.15 : -box.width * 0.15
        y: (box.height - side) / 2
        transform: Scale { origin.x: effectLoader.side / 2; xScale: effectLoader.mine ? 1 : -1 }
        active: box.effectPath !== "" && box.visibleNow
        source: "LottieSticker.qml"
        onLoaded: {
            item.once = true;
            item.path = box.effectPath;
        }
        Connections {
            target: effectLoader.item
            function onFinished() { box.effectPath = "" }
        }
    }

    // an emote's burst: copies of the playing picture (drawn once, shown
    // many times), thrown to the chat's middle and falling
    Loader {
        active: box.bursting && box.visibleNow
        z: 10
        sourceComponent: Item {
            id: burst
            property real t: 0
            NumberAnimation on t {
                from: 0; to: 1
                duration: 1700
                onFinished: box.bursting = false
            }
            Repeater {
                model: 12
                delegate: ShaderEffectSource {
                    readonly property real angle: (box.message.from_me ? Math.PI : 0) + (Math.random() - 0.5) * 2.6
                    readonly property real far: box.height * (1.5 + Math.random() * 4)
                    readonly property real turn: (Math.random() - 0.5) * 80
                    readonly property real size: 0.45 + Math.random() * 0.8
                    readonly property real out_: 1 - Math.pow(1 - burst.t, 3)
                    sourceItem: picture
                    live: true
                    width: box.width
                    height: box.height
                    x: Math.cos(angle) * far * out_
                    y: Math.sin(angle) * far * out_ + burst.t * burst.t * box.height * 1.5
                    rotation: turn * burst.t
                    scale: size * Math.min(1, burst.t * 6)
                    opacity: Math.min(1, (1 - burst.t) * 3)
                }
            }
        }
    }

    // video: play badge and length
    Rectangle {
        visible: box.isVideo
        anchors.centerIn: parent
        width: Kirigami.Units.iconSizes.large + Kirigami.Units.largeSpacing
        height: width
        radius: width / 2
        color: Qt.rgba(0, 0, 0, 0.55)
        Kirigami.Icon {
            anchors.centerIn: parent
            width: Kirigami.Units.iconSizes.medium
            height: width
            source: "media-playback-start"
            color: "white"
            isMask: true
        }
    }

    Rectangle {
        visible: box.isVideo && box.media.duration_ms > 0 || (!box.hasFile && !box.isSticker && box.media.size_bytes > 0)
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: Kirigami.Units.smallSpacing
        radius: Kirigami.Units.cornerRadius
        color: Qt.rgba(0, 0, 0, 0.6)
        width: badge.implicitWidth + Kirigami.Units.smallSpacing * 2
        height: badge.implicitHeight + 2
        Text {
            id: badge
            anchors.centerIn: parent
            color: "white"
            font: Kirigami.Theme.smallFont
            text: {
                const parts = [];
                if (box.isVideo && box.media.duration_ms > 0)
                    parts.push(Desktop.formatDuration(box.media.duration_ms));
                if (!box.hasFile && box.media.size_bytes > 0)
                    parts.push(Desktop.formatSize(box.media.size_bytes));
                return parts.join(" · ");
            }
        }
    }

    // not here yet: download button or progress
    Rectangle {
        visible: !box.hasFile && !box.isVideo
        anchors.centerIn: parent
        width: Kirigami.Units.iconSizes.large + Kirigami.Units.largeSpacing
        height: width
        radius: width / 2
        color: Qt.rgba(0, 0, 0, 0.55)
        Kirigami.Icon {
            anchors.centerIn: parent
            visible: !box.media.downloading
            width: Kirigami.Units.iconSizes.medium
            height: width
            source: box.media.download_error ? "view-refresh" : "download"
            color: "white"
            isMask: true
        }
        Loader {
            anchors.fill: parent
            active: !!box.media.downloading
            sourceComponent: QQC2.BusyIndicator { running: true }
        }
    }

    HoverHandler {
        cursorShape: Qt.PointingHandCursor
    }

    TapHandler {
        acceptedButtons: Qt.LeftButton
        onTapped: {
            if (box.isEmoji) {
                // TDLib passes the click on and answers with the effect
                // (played through Telegram.emojiEffect); without one the
                // emoji just plays again
                Messenger.call("emoji_click", {message_id: box.message.id}, (res, err) => {
                    if ((!res || !res.effect) && lottieLoader.item)
                        lottieLoader.item.replay();
                });
                return;
            }
            if (box.isEmote) {
                box.bursting = false;
                box.bursting = true;
                return;
            }
            if (box.isVideo || box.hasFile)
                box.openRequested(box.message);
            else if (!box.media.downloading)
                Messenger.call("media_download", {message_id: box.message.id});
        }
    }

    QQC2.ToolTip.visible: !!box.media.download_error && hover.hovered
    QQC2.ToolTip.text: box.media.download_error || ""
    HoverHandler { id: hover }
}
