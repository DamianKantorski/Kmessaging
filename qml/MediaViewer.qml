import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging
import "Helpers.js" as H

// full-window viewer for a picture, or a player for a video
QQC2.Popup {
    id: viewer

    property var message: null
    property url source: ""
    property string streamId: ""
    readonly property string kind: message ? message.body_case : ""
    readonly property bool gifFile: H.isGifFile(message)
    readonly property bool isVideo: H.isVideo(kind) && !gifFile
    readonly property var media: message ? (H.mediaOf(message) || ({})) : ({})

    function show(msg) {
        message = msg;
        streamId = "";
        const m = H.mediaOf(msg) || {};
        if (m.path) {
            source = Desktop.fileUrl(m.path);
        } else if (H.isGifFile(msg)) {
            // a GIF file is shown once it is here
            source = "";
            Messenger.call("media_download", {message_id: msg.id});
        } else if (H.isVideo(msg.body_case)) {
            // play while it downloads; the row gets its path when done
            source = "";
            Messenger.call("media_stream", {message_id: msg.id}, (res, err) => {
                if (res && viewer.message && viewer.message.id === msg.id) {
                    viewer.streamId = res.stream_id;
                    viewer.source = res.url;
                } else if (err) {
                    // no streaming for this one: download, then play
                    Messenger.call("media_download", {message_id: msg.id});
                }
            });
        }
        open();
    }

    // the row we show may get its path while we're open
    function refresh(msg) {
        if (!opened || !message || msg.id !== message.id)
            return;
        message = msg;
        const m = H.mediaOf(msg) || {};
        if (m.path && source.toString() === "")
            source = Desktop.fileUrl(m.path);
    }

    parent: QQC2.Overlay.overlay
    x: 0
    y: 0
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    modal: true
    focus: true
    padding: 0
    closePolicy: QQC2.Popup.CloseOnEscape

    onClosed: {
        source = "";
        message = null;
    }

    FileDialog {
        id: saveDialog
        fileMode: FileDialog.SaveFile
        currentFile: viewer.media.path ? "file:///" + viewer.media.path.split("/").pop() : ""
        onAccepted: {
            if (!Desktop.saveCopy(viewer.media.path, selectedFile))
                root.showError(qsTr("Could not save the file"));
        }
    }

    background: Rectangle { color: Qt.rgba(0, 0, 0, 0.92) }

    contentItem: Item {
        TapHandler {
            onTapped: ev => {
                if (!viewer.isVideo)
                    viewer.close();
            }
        }

        AnimatedImage {
            anchors.fill: parent
            anchors.margins: Kirigami.Units.gridUnit * 2
            visible: viewer.gifFile
            source: visible ? viewer.source : ""
            fillMode: Image.PreserveAspectFit
            cache: false
            playing: visible
        }

        Image {
            anchors.fill: parent
            anchors.margins: Kirigami.Units.gridUnit * 2
            visible: !viewer.isVideo && !viewer.gifFile
            source: visible ? viewer.source : ""
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            autoTransform: true
        }

        Loader {
            id: video
            anchors.fill: parent
            active: viewer.opened && viewer.isVideo
            source: "VideoPane.qml"
            onLoaded: {
                item.loop = Qt.binding(() => viewer.kind === "gif");
                item.fallbackDuration = Qt.binding(() => viewer.media.duration_ms || 0);
                item.topInset = Qt.binding(() => topBar.height);
                item.source = Qt.binding(() => viewer.source);
            }
        }

        // top: caption and actions
        RowLayout {
            id: topBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: Kirigami.Units.smallSpacing
            QQC2.Label {
                Layout.fillWidth: true
                color: "white"
                elide: Text.ElideRight
                text: viewer.message ? ((viewer.message.from_me ? qsTr("You") : (viewer.message.sender.name || viewer.message.sender.phone))
                                        + " · " + Desktop.formatDay(viewer.message.t_ms) + " " + Desktop.formatTime(viewer.message.t_ms)
                                        + (viewer.message.text ? " — " + viewer.message.text : "")) : ""
            }
            QQC2.ToolButton {
                icon.name: "document-save-as"
                icon.color: "white"
                display: QQC2.AbstractButton.IconOnly
                text: qsTr("Save as…")
                enabled: !!viewer.media.path
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: saveDialog.open()
            }
            QQC2.ToolButton {
                icon.name: "document-open"
                icon.color: "white"
                display: QQC2.AbstractButton.IconOnly
                text: qsTr("Open with another application")
                enabled: !!viewer.media.path
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: Desktop.openFile(viewer.media.path)
            }
            QQC2.ToolButton {
                icon.name: "window-close"
                icon.color: "white"
                display: QQC2.AbstractButton.IconOnly
                text: qsTr("Close")
                onClicked: viewer.close()
            }
        }

    }
}
