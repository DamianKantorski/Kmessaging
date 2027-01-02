import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging
import "Helpers.js" as H

// full-window viewer for a picture, or a player for a video; with a
// gallery (the chat's photos and videos, oldest first) the arrows, on the
// keyboard or at the sides, step through them
QQC2.Popup {
    id: viewer

    property var message: null
    property var gallery: []
    property int at: -1
    // a message's current row by id (the chat's, with its path once it is
    // downloaded); the gallery is a snapshot
    property var lookup: null
    readonly property bool canBack: at > 0
    readonly property bool canForward: at >= 0 && at < gallery.length - 1
    property url source: ""
    property string streamId: ""
    readonly property string kind: message ? message.body_case : ""
    readonly property bool gifFile: H.isGifFile(message)
    readonly property bool isVideo: H.isVideo(kind) && !gifFile
    readonly property var media: message ? (H.mediaOf(message) || ({})) : ({})

    function show(msg, list) {
        gallery = list || [];
        at = gallery.findIndex(m => m.id === msg.id);
        load(msg);
        open();
    }

    function step(by) {
        const next = at + by;
        if (next < 0 || next >= gallery.length)
            return;
        at = next;
        const item = gallery[next];
        const fresh = lookup ? lookup(item.id) : null;
        load(fresh && fresh.id ? fresh : item);
    }

    function load(msg) {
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
        } else {
            // a picture not downloaded yet: shown once it is
            source = "";
            Messenger.call("media_download", {message_id: msg.id});
        }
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
    // (from a film over the whole screen the first one leads back to the window)
    closePolicy: video.item && video.item.full ? QQC2.Popup.NoAutoClose : QQC2.Popup.CloseOnEscape

    onClosed: {
        source = "";
        message = null;
        gallery = [];
        at = -1;
    }

    Shortcut {
        sequence: "Left"
        enabled: viewer.opened && viewer.gallery.length > 1
        onActivated: viewer.step(-1)
    }
    Shortcut {
        sequence: "Right"
        enabled: viewer.opened && viewer.gallery.length > 1
        onActivated: viewer.step(1)
    }

    FileDialog {
        id: saveDialog
        fileMode: FileDialog.SaveFile
        onAccepted: {
            if (!Desktop.saveCopy(viewer.media.path, selectedFile))
                root.showError(qsTr("Could not save the file"));
        }
    }

    background: Rectangle { color: Qt.rgba(0, 0, 0, 0.92) }

    contentItem: Item {
        ZoomPane {
            id: pane
            anchors.fill: parent
            anchors.margins: Desktop.phone ? 0 : Kirigami.Units.gridUnit * 2
            visible: !viewer.isVideo
            source: visible ? viewer.source : ""
            moving: viewer.gifFile
            swipes: Desktop.phone
            mostPixels: Desktop.phone ? 4096 : 0
            canBack: viewer.canBack
            canForward: viewer.canForward
            onTapped: viewer.close()
            onDismissed: viewer.close()
            onStepped: by => viewer.step(by)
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
                item.swipes = Desktop.phone;
                item.canBack = Qt.binding(() => viewer.canBack);
                item.canForward = Qt.binding(() => viewer.canForward);
                item.stepped.connect(by => viewer.step(by));
                item.dismissed.connect(() => viewer.close());
                item.arrowsSeek = Qt.binding(() => viewer.gallery.length <= 1);
            }
        }

        // the gallery's arrows at the sides, and where we are in it
        Repeater {
            model: viewer.gallery.length > 1 ? [-1, 1] : []
            delegate: QQC2.RoundButton {
                required property int modelData
                // (a picture made larger is looked at, and dragged, all over)
                visible: viewer.isVideo || !pane.zoomed
                anchors.verticalCenter: parent.verticalCenter
                x: modelData < 0 ? Kirigami.Units.largeSpacing
                                 : parent.width - width - Kirigami.Units.largeSpacing
                width: Kirigami.Units.gridUnit * 3
                height: width
                enabled: modelData < 0 ? viewer.canBack : viewer.canForward
                opacity: enabled ? 0.85 : 0.25
                icon.name: modelData < 0 ? "go-previous" : "go-next"
                icon.color: "white"
                icon.width: Kirigami.Units.iconSizes.medium
                icon.height: Kirigami.Units.iconSizes.medium
                text: modelData < 0 ? qsTr("Previous") : qsTr("Next")
                display: QQC2.AbstractButton.IconOnly
                background: Rectangle { radius: width / 2; color: Qt.rgba(0, 0, 0, 0.5) }
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: viewer.step(modelData)
            }
        }

        QQC2.Label {
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottomMargin: Kirigami.Units.largeSpacing
            visible: viewer.gallery.length > 1 && viewer.at >= 0 && !viewer.isVideo
            color: "white"
            text: qsTr("%1 of %2").arg(viewer.at + 1).arg(viewer.gallery.length)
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
                icon.name: "edit-copy"
                icon.color: "white"
                display: QQC2.AbstractButton.IconOnly
                text: qsTr("Copy image")
                visible: !!viewer.media.path && viewer.message && viewer.message.body_case === "image"
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: Desktop.copyImage(viewer.media.path)
            }
            QQC2.ToolButton {
                icon.name: "document-save-as"
                icon.color: "white"
                display: QQC2.AbstractButton.IconOnly
                text: root.goesToGallery(viewer.media.path) ? qsTr("Save in the gallery") : qsTr("Save as…")
                enabled: !!viewer.media.path
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: {
                    if (root.goesToGallery(viewer.media.path)) {
                        root.saveInGallery(viewer.media.path);
                        return;
                    }
                    saveDialog.currentFile = Desktop.saveTarget(viewer.media.path);
                    saveDialog.open();
                }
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
