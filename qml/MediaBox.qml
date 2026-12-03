import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import WhatevrKde
import "Helpers.js" as H

// a picture, video, gif, round video or sticker inside a bubble
Item {
    id: box

    required property var message   // the MessageRow
    property real maxWidth: Kirigami.Units.gridUnit * 18
    property real maxHeight: Kirigami.Units.gridUnit * 20

    readonly property string kind: message.body_case
    readonly property var media: H.mediaOf(message) || ({})
    readonly property bool isSticker: kind === "sticker"
    readonly property bool isVideo: H.isVideo(kind)
    readonly property bool hasFile: !!media.path
    readonly property string shownPath: isVideo ? (media.thumbnail_path || "")
                                                : (media.path || media.thumbnail_path || "")

    signal openRequested(var message)

    readonly property real naturalW: media.width > 0 ? media.width : Kirigami.Units.gridUnit * 16
    readonly property real naturalH: media.height > 0 ? media.height : Kirigami.Units.gridUnit * 12
    readonly property real scale_: isSticker ? Math.min(1, Kirigami.Units.gridUnit * 8 / Math.max(naturalW, naturalH))
                                             : Math.min(1, maxWidth / naturalW, maxHeight / naturalH)

    implicitWidth: Math.max(Kirigami.Units.gridUnit * 6, naturalW * scale_)
    implicitHeight: Math.max(Kirigami.Units.gridUnit * (isSticker ? 4 : 5), naturalH * scale_)

    Rectangle {
        anchors.fill: parent
        radius: box.kind === "video_note" ? width / 2 : Kirigami.Units.cornerRadius
        color: box.isSticker ? "transparent" : Qt.rgba(0, 0, 0, 0.15)
        clip: true

        Image {
            id: img
            anchors.fill: parent
            source: box.shownPath ? Desktop.fileUrl(box.shownPath) : ""
            fillMode: box.isSticker ? Image.PreserveAspectFit : Image.PreserveAspectCrop
            asynchronous: true
            smooth: true
            mipmap: true
            sourceSize.width: Math.ceil(box.implicitWidth * Screen.devicePixelRatio)
            sourceSize.height: Math.ceil(box.implicitHeight * Screen.devicePixelRatio)
            // the thumbnail is tiny; let it be a blur until the real one lands
            opacity: status === Image.Ready ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Kirigami.Units.shortDuration } }
        }

        AnimatedImage {
            anchors.fill: parent
            visible: box.isSticker && box.message.sticker && box.message.sticker.animated && !box.message.sticker.lottie && box.hasFile
            source: visible ? Desktop.fileUrl(box.media.path) : ""
            fillMode: Image.PreserveAspectFit
            // no frame cache: with it every sticker keeps all its frames
            // decoded at full size (a 512 px, 60-frame one is ~60 MB), and
            // they are decoded at the size they are drawn at
            cache: false
            // (stickers are square; a box would stretch frames to fill it)
            sourceSize.width: Math.ceil(Math.min(width, height) * Screen.devicePixelRatio)
            sourceSize.height: Math.ceil(Math.min(width, height) * Screen.devicePixelRatio)
            // only animated while somebody can see it
            playing: visible && Qt.application.state === Qt.ApplicationActive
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
        QQC2.Label {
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
            if (box.isVideo || box.hasFile)
                box.openRequested(box.message);
            else if (!box.media.downloading)
                Client.call("media_download", {message_id: box.message.id});
        }
    }

    QQC2.ToolTip.visible: !!box.media.download_error && hover.hovered
    QQC2.ToolTip.text: box.media.download_error || ""
    HoverHandler { id: hover }
}
