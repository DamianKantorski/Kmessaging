import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// Telegram's stickers and saved GIFs, to send with one click: the sticker
// sets you installed (with the recent and favourite ones first) and your
// saved GIFs. The files are already on Telegram's servers; nothing is
// uploaded. Previews come in as they download.
QQC2.Popup {
    id: picker

    // the item clicked: {kind: "sticker"|"animation", file_id, width, height,
    // duration, emoji}
    signal picked(var item)

    width: Kirigami.Units.gridUnit * 24
    height: Kirigami.Units.gridUnit * 22
    padding: Kirigami.Units.smallSpacing
    margins: Kirigami.Units.smallSpacing
    modal: false
    focus: true
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside

    // what the grid shows: "recent", "favorite", a set id, or "gifs"
    property string current: "recent"
    property string error: ""
    property bool loading: false

    ListModel { id: sets }
    ListModel { id: items }

    onOpened: {
        if (sets.count === 0)
            loadSets();
        show(current);
    }

    // every field present (a ListModel takes its roles from the first row)
    function norm(it) {
        it = it || {};
        return {kind: it.kind || "sticker", file_id: it.file_id || 0, width: it.width || 0,
                height: it.height || 0, duration: it.duration || 0, emoji: it.emoji || "",
                preview_file_id: it.preview_file_id || 0, preview_path: it.preview_path || "",
                preview_lottie: !!it.preview_lottie, preview_data: it.preview_data || ""};
    }

    function loadSets() {
        Messenger.callOn("telegram", "sticker_sets", {}, (res, err) => {
            sets.clear();
            if (!res)
                return;
            for (const s of res.sets)
                sets.append(Object.assign({setId: s.id, title: s.title}, norm(s.cover)));
        });
    }

    function show(which) {
        current = which;
        items.clear();
        error = "";
        loading = true;
        const done = (res, err) => {
            if (which !== current)
                return;
            loading = false;
            if (!res) {
                error = err ? err.message : "";
                return;
            }
            for (const it of res.items)
                items.append(norm(it));
        };
        if (which === "gifs")
            Messenger.callOn("telegram", "animations", {}, done);
        else
            Messenger.callOn("telegram", "stickers", {set: which}, done);
    }

    // a preview landed: into the item (or the set's cover) waiting for it
    Connections {
        target: Telegram
        function onPickerFileReady(fileId, path) {
            for (let i = 0; i < items.count; ++i)
                if (items.get(i).preview_file_id === fileId)
                    items.setProperty(i, "preview_path", path);
            for (let i = 0; i < sets.count; ++i)
                if (sets.get(i).preview_file_id === fileId)
                    sets.setProperty(i, "preview_path", path);
        }
    }

    component Preview: Item {
        id: prev
        required property var item
        property string path: item.preview_path || ""
        // a Lottie sticker plays once, then stays still
        Loader {
            anchors.fill: parent
            active: !!prev.item.preview_lottie && prev.path !== "" && Stickers.lottiePlays
            source: "LottieSticker.qml"
            onLoaded: {
                item.once = true;
                item.path = Qt.binding(() => prev.path);
            }
        }
        Image {
            anchors.fill: parent
            visible: !prev.item.preview_lottie
            // (a Lottie's file is no picture)
            source: prev.item.preview_lottie ? "" : prev.path ? Desktop.thumbUrl(prev.path) : (prev.item.preview_data || "")
            sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
            sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
            fillMode: prev.item.kind === "animation" ? Image.PreserveAspectCrop : Image.PreserveAspectFit
            asynchronous: true
        }
        // nothing to show yet: its emoji
        QQC2.Label {
            anchors.centerIn: parent
            visible: !prev.path && !prev.item.preview_data
            text: prev.item.emoji || ""
            font.pixelSize: Math.round(parent.height * 0.5)
        }
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        QQC2.TabBar {
            Layout.fillWidth: true
            currentIndex: picker.current === "gifs" ? 1 : 0
            // baselineOffset: Kirigami's style 6.13 reads it from a
            // contentItem it leaves null (an error in the log)
            QQC2.TabButton {
                baselineOffset: 0
                text: qsTr("Stickers")
                onClicked: if (picker.current === "gifs") picker.show("recent")
            }
            QQC2.TabButton {
                baselineOffset: 0
                text: qsTr("GIFs")
                onClicked: picker.show("gifs")
            }
        }

        // the sets: recent, favourites, then each installed one by its cover
        ListView {
            id: setBar
            visible: picker.current !== "gifs"
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 2.2
            orientation: ListView.Horizontal
            spacing: 2
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            header: Row {
                spacing: 2
                QQC2.ToolButton {
                    icon.name: "document-open-recent"
                    checkable: true
                    checked: picker.current === "recent"
                    onClicked: picker.show("recent")
                    QQC2.ToolTip.text: qsTr("Recent")
                    QQC2.ToolTip.visible: hovered
                }
                QQC2.ToolButton {
                    icon.name: "favorite"
                    checkable: true
                    checked: picker.current === "favorite"
                    onClicked: picker.show("favorite")
                    QQC2.ToolTip.text: qsTr("Favourites")
                    QQC2.ToolTip.visible: hovered
                }
            }
            model: sets
            delegate: QQC2.ToolButton {
                id: setButton
                required property var model
                readonly property string setId: model.setId
                readonly property string title: model.title
                height: setBar.height
                width: height
                checkable: true
                checked: picker.current === setId
                onClicked: picker.show(setId)
                QQC2.ToolTip.text: title
                QQC2.ToolTip.visible: hovered
                contentItem: Preview { item: setButton.model }
            }
        }

        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            GridView {
                id: grid
                clip: true
                readonly property bool gifs: picker.current === "gifs"
                cellWidth: Math.floor(width / (gifs ? 3 : 5))
                cellHeight: gifs ? Math.round(cellWidth * 0.75) : cellWidth
                model: items
                delegate: QQC2.ItemDelegate {
                    id: cell
                    required property var model
                    width: grid.cellWidth
                    height: grid.cellHeight
                    padding: 2
                    contentItem: Preview { item: cell.model }
                    onClicked: {
                        picker.picked({kind: cell.model.kind, file_id: cell.model.file_id,
                                       width: cell.model.width, height: cell.model.height,
                                       duration: cell.model.duration, emoji: cell.model.emoji});
                        picker.close();
                    }
                    QQC2.ToolTip.text: cell.model.emoji || ""
                    QQC2.ToolTip.visible: hovered && !!cell.model.emoji
                }
                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 2
                    visible: !picker.loading && items.count === 0
                    text: picker.error ? picker.error
                        : grid.gifs ? qsTr("No saved GIFs")
                        : picker.current === "recent" ? qsTr("No recent stickers")
                        : picker.current === "favorite" ? qsTr("No favourite stickers")
                        : qsTr("This set is empty")
                    explanation: grid.gifs ? qsTr("GIFs you save in Telegram show up here.") : ""
                }
                QQC2.BusyIndicator {
                    anchors.centerIn: parent
                    running: picker.loading
                    visible: running
                }
            }
        }
    }
}
