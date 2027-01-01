import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// Telegram's stickers and saved GIFs, to send with one click: the sticker
// sets you installed (with the recent and favourite ones first) and your
// saved GIFs. The files are already on Telegram's servers; nothing is
// uploaded. Previews come in as they download.
//
// And in every network the emotes (Emotes, C++): sets fetched from 7TV when
// asked for, the Gadu-Gadu one with a button.
QQC2.Popup {
    id: picker

    // the item clicked: {kind: "sticker"|"animation", file_id, width, height,
    // duration, emoji}
    signal picked(var item)
    // an emote: its set and its id
    signal emotePicked(string set, string emote)

    // a Telegram chat: with Telegram's own stickers and GIFs
    property bool telegram: false
    readonly property bool emotes: current === "emotes"
    // the emote set shown, and what is searched in it
    property string emoteSet: ""
    property bool adding: false
    function pickSet() {
        const all = Emotes.sets;
        if (!all.some(s => s.id === emoteSet))
            emoteSet = all.length > 0 ? all[0].id : "";
        adding = all.length === 0;
    }
    Connections {
        target: Emotes
        function onSetsChanged() { picker.pickSet() }
        function onSetAdded(set) { picker.emoteSet = set; picker.adding = false }
    }

    readonly property Item room: QQC2.Overlay.overlay
    width: Math.min(Kirigami.Units.gridUnit * 24, room ? room.width - margins * 2 : Infinity)
    height: Math.min(Kirigami.Units.gridUnit * 22, room ? room.height - margins * 2 : Infinity)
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
        pickSet();
        if (!telegram) {
            current = "emotes";
            return;
        }
        if (sets.count === 0)
            loadSets();
        if (!emotes)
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
        if (which === "emotes")
            return;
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

    Component {
        id: emotesPage
        ColumnLayout {
            spacing: Kirigami.Units.smallSpacing

            // the sets by their first picture, one more, search
            RowLayout {
                Layout.fillWidth: true
                visible: Emotes.sets.length > 0
                Repeater {
                    model: Emotes.sets
                    delegate: QQC2.ToolButton {
                        id: setTab
                        required property var modelData
                        implicitWidth: Kirigami.Units.gridUnit * 2.2
                        implicitHeight: implicitWidth
                        checkable: true
                        checked: !picker.adding && picker.emoteSet === modelData.id
                        onClicked: {
                            picker.emoteSet = modelData.id;
                            picker.adding = false;
                            checked = Qt.binding(() => !picker.adding && picker.emoteSet === setTab.modelData.id);
                        }
                        QQC2.ToolTip.text: modelData.name
                        QQC2.ToolTip.visible: hovered
                        contentItem: Image {
                            source: setTab.modelData.cover
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                    }
                }
                QQC2.ToolButton {
                    id: addTab
                    icon.name: "list-add"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Add a set of emotes")
                    checkable: true
                    checked: picker.adding
                    onClicked: {
                        picker.adding = true;
                        checked = Qt.binding(() => picker.adding);
                    }
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                }
                QQC2.TextField {
                    id: search
                    Layout.fillWidth: true
                    visible: !picker.adding
                    placeholderText: qsTr("Search emotes")
                }
                QQC2.ToolButton {
                    visible: !picker.adding
                    icon.name: "edit-delete"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Remove this set")
                    onClicked: Emotes.remove(picker.emoteSet)
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                }
            }

            QQC2.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !picker.adding
                GridView {
                    id: emoteGrid
                    clip: true
                    cellWidth: Math.floor(width / 5)
                    cellHeight: Math.round(cellWidth * 0.75)
                    // (sets named so that a change of them asks again)
                    model: { Emotes.sets; return picker.emoteSet === "" ? [] : Emotes.emotes(picker.emoteSet, search.text + search.preeditText) }
                    delegate: QQC2.ItemDelegate {
                        id: emoteCell
                        required property var modelData
                        width: emoteGrid.cellWidth
                        height: emoteGrid.cellHeight
                        padding: Kirigami.Units.smallSpacing
                        contentItem: Item {
                            MovingPicture {
                                anchors.centerIn: parent
                                // the files are four times the size they were
                                // drawn at: that by half as much again, or what
                                // the cell has room for
                                readonly property real zoom: Math.min(0.375, parent.width / emoteCell.modelData.width,
                                                                      parent.height / emoteCell.modelData.height)
                                width: emoteCell.modelData.width * zoom
                                height: emoteCell.modelData.height * zoom
                                source: emoteCell.modelData.source
                                playing: Settings.animatedStickers && picker.opened
                                sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio), Math.ceil(height * Screen.devicePixelRatio))
                            }
                        }
                        onClicked: {
                            picker.emotePicked(picker.emoteSet, modelData.id);
                            picker.close();
                        }
                        QQC2.ToolTip.text: modelData.name
                        QQC2.ToolTip.visible: hovered
                        Accessible.name: modelData.name
                    }
                    Kirigami.PlaceholderMessage {
                        anchors.centerIn: parent
                        width: parent.width - Kirigami.Units.gridUnit * 2
                        visible: emoteGrid.count === 0
                        text: qsTr("No such emote")
                    }
                }
            }

            // adding one
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: Kirigami.Units.largeSpacing
                visible: picker.adding
                spacing: Kirigami.Units.smallSpacing
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Animated emotes to send with one click. A set is downloaded from 7TV (7tv.app) to this computer.")
                }
                QQC2.Button {
                    // (shortened where there is no room: a phone)
                    Layout.fillWidth: true
                    Layout.maximumWidth: implicitWidth
                    visible: !Emotes.hasGaduGadu
                    enabled: !Emotes.busy
                    icon.name: "download"
                    text: qsTr("Download the Gadu-Gadu emotes (19 MB)")
                    onClicked: Emotes.addGaduGadu()
                }
                RowLayout {
                    Layout.fillWidth: true
                    QQC2.TextField {
                        id: address
                        Layout.fillWidth: true
                        enabled: !Emotes.busy
                        placeholderText: "https://7tv.app/emote-sets/…"
                        onAccepted: if (text.trim() !== "") Emotes.add(text)
                    }
                    QQC2.Button {
                        text: qsTr("Add")
                        enabled: !Emotes.busy && address.text.trim() !== ""
                        onClicked: Emotes.add(address.text)
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: Emotes.busy
                    ProgressLine {
                        Layout.fillWidth: true
                        value: Emotes.progress
                        indeterminate: Emotes.progress === 0
                    }
                    QQC2.ToolButton {
                        icon.name: "dialog-cancel"
                        display: QQC2.AbstractButton.IconOnly
                        text: qsTr("Cancel")
                        onClicked: Emotes.cancel()
                        QQC2.ToolTip.text: text
                        QQC2.ToolTip.visible: hovered
                    }
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: Emotes.error !== ""
                    wrapMode: Text.Wrap
                    text: Emotes.error
                    color: Kirigami.Theme.negativeTextColor
                }
                Item { Layout.fillHeight: true }
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        QQC2.TabBar {
            Layout.fillWidth: true
            visible: picker.telegram
            currentIndex: picker.emotes ? 2 : picker.current === "gifs" ? 1 : 0
            // baselineOffset: Kirigami's style 6.13 reads it from a
            // contentItem it leaves null (an error in the log)
            QQC2.TabButton {
                baselineOffset: 0
                text: qsTr("Stickers")
                onClicked: if (picker.current === "gifs" || picker.emotes) picker.show("recent")
            }
            QQC2.TabButton {
                baselineOffset: 0
                text: qsTr("GIFs")
                onClicked: picker.show("gifs")
            }
            QQC2.TabButton {
                baselineOffset: 0
                text: qsTr("Emotes")
                onClicked: picker.show("emotes")
            }
        }

        // the sets: recent, favourites, then each installed one by its cover
        ListView {
            id: setBar
            visible: picker.current !== "gifs" && !picker.emotes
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

        // ------------------------------------------------------- the emotes
        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: active
            // the pictures move: only while they are in sight
            active: picker.emotes && picker.opened
            sourceComponent: emotesPage
        }

        QQC2.ScrollView {
            visible: !picker.emotes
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
