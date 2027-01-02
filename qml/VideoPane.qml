import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtMultimedia
import org.kde.kirigami as Kirigami
import Kmessaging

// The video half of the viewer. It lives in its own file and is loaded by
// url, so QtMultimedia (and the FFmpeg plugin, which probes GPU decoders as
// it starts) is only brought in once somebody actually plays a video.
Item {
    id: pane

    property url source: ""
    property bool loop: false
    property real fallbackDuration: 0
    property real topInset: 0
    // in a gallery the arrows step between pictures: seeking is Shift+arrow
    property bool arrowsSeek: true

    function switchTo(url) {
        const pos = player.position;
        source = url;
        player.position = pos;
        player.play();
    }
    function toggle() {
        player.playbackState === MediaPlayer.PlayingState ? player.pause() : player.play();
    }

    // the whole screen, and back to what the window was: also when the film is
    // left, or the app stays there without the phone's bars
    readonly property bool full: root.visibility === Window.FullScreen
    property int before: Window.Windowed
    function fullScreen(on) {
        if (on === full)
            return;
        if (on) {
            before = root.visibility;
            root.showFullScreen();
        } else {
            root.visibility = before;
        }
    }

    // a finger's: to the next one, or down and away
    property bool swipes: false
    property bool canBack: false
    property bool canForward: false
    signal stepped(int by)
    signal dismissed()

    readonly property bool playing: player.playbackState === MediaPlayer.PlayingState
    onPlayingChanged: Desktop.keepLit(playing)
    Component.onDestruction: {
        fullScreen(false);
        Desktop.keepLit(false);
        player.stop();
    }

    MediaPlayer {
        id: player
        source: pane.source
        videoOutput: videoOut
        audioOutput: AudioOutput { id: audioOut; device: AudioDevices.outputDevice; volume: AudioDevices.gain }
        loops: pane.loop ? MediaPlayer.Infinite : 1
        onSourceChanged: if (source.toString() !== "") play()
        onErrorOccurred: (error, errorString) => root.showError(qsTr("Player: %1").arg(errorString))
    }

    VideoOutput {
        id: videoOut
        anchors.fill: parent
        anchors.topMargin: pane.topInset
        anchors.bottomMargin: controls.height + Kirigami.Units.largeSpacing
        transform: Translate { id: dragged }
        DragHandler {
            target: null
            enabled: pane.swipes
            onActiveChanged: {
                if (active) {
                    settle.stop();
                    return;
                }
                const dx = dragged.x, far = Math.min(pane.width, pane.height) * 0.2;
                if (Math.abs(dx) > far && (dx > 0 ? pane.canBack : pane.canForward)) {
                    dragged.x = 0;
                    pane.stepped(dx > 0 ? -1 : 1);
                } else if (dragged.y > far) {
                    pane.dismissed();
                } else {
                    settle.start();
                }
            }
            onActiveTranslationChanged: {
                if (!active)
                    return;
                const t = activeTranslation;
                const aside = Math.abs(t.x) > Math.abs(t.y);
                // (held back where there is nothing that way)
                dragged.x = aside ? t.x * ((t.x > 0 ? pane.canBack : pane.canForward) ? 1 : 0.25) : 0;
                dragged.y = aside ? 0 : Math.max(0, t.y);
            }
        }
        ParallelAnimation {
            id: settle
            NumberAnimation { target: dragged; property: "x"; to: 0; duration: Motion.ms(150); easing.type: Easing.OutCubic }
            NumberAnimation { target: dragged; property: "y"; to: 0; duration: Motion.ms(150); easing.type: Easing.OutCubic }
        }
        TapHandler {
            onTapped: pane.toggle()
            onDoubleTapped: pane.fullScreen(!pane.full)
        }
    }

    QQC2.BusyIndicator {
        anchors.centerIn: parent
        running: pane.source.toString() === "" || player.mediaStatus === MediaPlayer.LoadingMedia
                 || player.mediaStatus === MediaPlayer.BufferingMedia || player.mediaStatus === MediaPlayer.StalledMedia
        visible: running
    }

    GridLayout {
        id: controls
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Kirigami.Units.largeSpacing
        columnSpacing: Kirigami.Units.smallSpacing
        rowSpacing: 0
        // one row; on a phone the film's place has one of its own above, and
        // the loudness is its buttons'
        columns: Desktop.phone ? 3 : 6
        QQC2.ToolButton {
            Layout.row: Desktop.phone ? 1 : 0
            Layout.column: 0
            icon.name: player.playbackState === MediaPlayer.PlayingState ? "media-playback-pause" : "media-playback-start"
            icon.color: "white"
            onClicked: pane.toggle()
        }
        QQC2.Label {
            Layout.row: Desktop.phone ? 1 : 0
            Layout.column: 1
            Layout.fillWidth: Desktop.phone
            color: "white"
            text: Desktop.formatDuration(player.position) + " / " + Desktop.formatDuration(player.duration || pane.fallbackDuration)
        }
        QQC2.Slider {
            Layout.row: 0
            Layout.column: Desktop.phone ? 0 : 2
            Layout.columnSpan: Desktop.phone ? 3 : 1
            Layout.fillWidth: true
            from: 0
            to: Math.max(1, player.duration)
            value: player.position
            enabled: player.seekable
            onMoved: player.position = value
        }
        QQC2.ToolButton {
            Layout.row: 0
            Layout.column: 3
            visible: !Desktop.phone
            // (a screen recording often has no sound at all)
            readonly property bool soundless: player.mediaStatus >= MediaPlayer.LoadedMedia && !player.hasAudio
            icon.name: audioOut.muted || soundless ? "audio-volume-muted" : "audio-volume-high"
            icon.color: "white"
            opacity: soundless ? 0.5 : 1
            QQC2.ToolTip.text: qsTr("This video has no sound")
            QQC2.ToolTip.visible: hovered && soundless
            onClicked: audioOut.muted = !audioOut.muted
        }
        QQC2.Slider {
            Layout.row: 0
            Layout.column: 4
            visible: !Desktop.phone
            Layout.preferredWidth: Kirigami.Units.gridUnit * 5
            from: 0
            to: 1
            value: AudioDevices.volume
            onMoved: AudioDevices.volume = value
        }
        QQC2.ToolButton {
            Layout.row: Desktop.phone ? 1 : 0
            Layout.column: Desktop.phone ? 2 : 5
            icon.name: pane.full ? "view-restore" : "view-fullscreen"
            icon.color: "white"
            onClicked: pane.fullScreen(!pane.full)
        }
    }

    Shortcut {
        sequences: [StandardKey.Back, "Escape"]
        enabled: pane.full
        onActivated: pane.fullScreen(false)
    }
    Shortcut {
        sequence: "Space"
        onActivated: pane.toggle()
    }
    Shortcut {
        sequence: pane.arrowsSeek ? "Left" : "Shift+Left"
        onActivated: player.position = Math.max(0, player.position - 5000)
    }
    Shortcut {
        sequence: pane.arrowsSeek ? "Right" : "Shift+Right"
        onActivated: player.position = Math.min(player.duration, player.position + 5000)
    }
    Shortcut {
        sequence: "F"
        onActivated: pane.fullScreen(!pane.full)
    }
}
