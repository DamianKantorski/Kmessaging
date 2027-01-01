import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// A popup of emoji laid out as Plasma's own picker: the categories down a
// side bar (recently used, all, then each group), the chosen one's name
// over a grid of large emoji, search (Polish or English) beside it.
// Stays open while you pick several; Esc or a click outside closes it.
QQC2.Popup {
    id: picker

    // close after one pick (reactions) or stay for more (composer)
    property bool closeOnPick: false
    // opened from the keyboard (Right Shift+↑ in the composer): the arrows
    // move through the emoji while the search field keeps the typing,
    // Enter or Tab takes one and closes
    property bool keyboardMode: false
    function openForKeys() {
        keyboardMode = true;
        EmojiModel.group = -1;   // recently used
        open();
    }
    onClosed: keyboardMode = false

    signal picked(string emoji)

    // (on a phone what there is of it: no wider than the window)
    readonly property Item room: QQC2.Overlay.overlay
    width: Math.min(Kirigami.Units.gridUnit * 30, room ? room.width - margins * 2 : Infinity)
    height: Math.min(Kirigami.Units.gridUnit * 24, room ? room.height - margins * 2 : Infinity)
    padding: 0
    // kept inside the window: opened from a pane at the right edge it used
    // to run off it
    margins: Kirigami.Units.smallSpacing
    modal: false
    focus: true
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside

    // the emoji as large as Plasma's picker draws them
    readonly property real emojiSize: Kirigami.Units.gridUnit * 1.9
    readonly property real cellSize: Kirigami.Units.gridUnit * 3.1

    onOpened: {
        search.text = "";
        // (a phone's keyboard would take the place: there when it is asked for)
        if (Desktop.phone) {
            Qt.inputMethod.hide();
            picker.forceActiveFocus();
        } else
            search.forceActiveFocus();
        grid.currentIndex = grid.count > 0 ? 0 : -1;
        grid.positionViewAtBeginning();
    }

    function pick(e) {
        EmojiModel.markUsed(e);
        picked(e);
        if (closeOnPick || keyboardMode)
            close();
        else if (Desktop.phone)
            Qt.callLater(() => { if (picker.opened) picker.forceActiveFocus(); }); // (back closes it, not the chat)
    }
    // the emoji the keys are on (the first when none yet)
    function pickCurrent() {
        if (grid.count === 0)
            return false;
        if (grid.currentIndex < 0)
            grid.currentIndex = 0;
        picker.pick(grid.currentItem.emojiText);
        return true;
    }

    function groupName(id) {
        for (const g of EmojiModel.groups)
            if (g.id === id)
                return g.name;
        return "";
    }

    contentItem: RowLayout {
        spacing: 0

        // the categories
        ListView {
            id: sidebar
            Layout.fillHeight: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 2.6
            Layout.topMargin: Kirigami.Units.smallSpacing
            Layout.bottomMargin: Kirigami.Units.smallSpacing
            model: EmojiModel.groups
            spacing: 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            delegate: QQC2.ToolButton {
                required property var modelData
                anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
                // all eleven fit the popup's height
                width: Kirigami.Units.gridUnit * 2.1
                height: Kirigami.Units.gridUnit * 1.85
                icon.name: modelData.icon
                icon.width: Kirigami.Units.iconSizes.smallMedium
                icon.height: Kirigami.Units.iconSizes.smallMedium
                display: QQC2.AbstractButton.IconOnly
                text: modelData.name
                checkable: true
                checked: EmojiModel.group === modelData.id && search.typed.length === 0
                onClicked: {
                    search.text = "";
                    EmojiModel.group = modelData.id;
                    grid.positionViewAtBeginning();
                }
                QQC2.ToolTip.text: modelData.name
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
        }

        Kirigami.Separator {
            Layout.fillHeight: true
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // the category's name, search beside it
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                Layout.leftMargin: Kirigami.Units.largeSpacing
                spacing: Kirigami.Units.largeSpacing
                Kirigami.Heading {
                    Layout.fillWidth: true
                    level: 2
                    elide: Text.ElideRight
                    text: search.typed.length > 0 ? qsTr("Search results") : picker.groupName(EmojiModel.group)
                }
                QuietSearchField {
                    id: search
                    // Ctrl+F is the chat's search (ChatPane)
                    shortcuts: []
                    Layout.preferredWidth: Math.min(Kirigami.Units.gridUnit * 11, picker.width * 0.45)
                    placeholderText: qsTr("Search…")
                    QQC2.ToolTip.text: qsTr("Search emoji (e.g. heart, cat, smile)…")
                    QQC2.ToolTip.visible: hovered && text.length === 0
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                    onTypedChanged: {
                        EmojiModel.query = typed;
                        grid.currentIndex = grid.count > 0 ? 0 : -1;
                    }
                    Keys.onReturnPressed: if (grid.count > 0) picker.pick(EmojiModel.data(EmojiModel.index(0, 0), Qt.UserRole + 1))
                    Keys.onPressed: event => {
                        if (!picker.keyboardMode) {
                            if (event.key === Qt.Key_Down) {
                                grid.forceActiveFocus();
                                event.accepted = true;
                            }
                            return;
                        }
                        // the arrows walk the grid, the field keeps the typing
                        switch (event.key) {
                        case Qt.Key_Left: grid.moveCurrentIndexLeft(); break;
                        case Qt.Key_Right: grid.moveCurrentIndexRight(); break;
                        case Qt.Key_Up: grid.moveCurrentIndexUp(); break;
                        case Qt.Key_Down: grid.moveCurrentIndexDown(); break;
                        case Qt.Key_Tab:
                        case Qt.Key_Return:
                        case Qt.Key_Enter:
                            picker.pickCurrent();
                            break;
                        default:
                            return;
                        }
                        event.accepted = true;
                    }
                }
            }

            Kirigami.Separator {
                Layout.fillWidth: true
            }

            QQC2.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff

                GridView {
                    id: grid
                    property string hoveredName: ""
                    model: EmojiModel
                    clip: true
                    leftMargin: Kirigami.Units.smallSpacing
                    topMargin: Kirigami.Units.smallSpacing
                    // whole cells across: the leftover spread between them
                    cellWidth: Math.floor((width - leftMargin) / Math.max(1, Math.floor((width - leftMargin) / picker.cellSize)))
                    cellHeight: picker.cellSize
                    keyNavigationEnabled: true
                    Keys.onReturnPressed: if (currentIndex >= 0) picker.pick(currentItem.emojiText)

                    delegate: QQC2.ItemDelegate {
                        id: cell
                        required property string emoji
                        required property string name
                        required property string shortcode
                        readonly property string emojiText: emoji
                        width: grid.cellWidth
                        height: grid.cellHeight
                        padding: 0
                        highlighted: GridView.isCurrentItem && (grid.activeFocus || picker.keyboardMode)
                        // drawn by the colour emoji font at full size, smoothly
                        // scaled, not as a button's small label
                        contentItem: Text {
                            text: cell.emoji
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            font.family: Settings.emojiFamily(cell.emoji, Settings.ownEmoji)
                            font.pixelSize: picker.emojiSize
                            renderType: Text.QtRendering
                            scale: cell.pressed ? 0.88 : cell.hovered ? 1.08 : 1
                            Behavior on scale { NumberAnimation { duration: Kirigami.Units.shortDuration } }
                        }
                        onHoveredChanged: if (hovered) grid.hoveredName = name + (shortcode ? "  :" + shortcode + ":" : "")
                        onClicked: picker.pick(emoji)
                    }

                    Kirigami.PlaceholderMessage {
                        anchors.centerIn: parent
                        width: parent.width - Kirigami.Units.gridUnit * 2
                        visible: grid.count === 0
                        text: search.typed ? qsTr("Nothing found") : qsTr("Recently used emoji will appear here")
                    }
                }
            }

            Kirigami.Separator {
                visible: !Desktop.phone
                Layout.fillWidth: true
            }

            // the emoji under the pointer: its name and shortcode
            QQC2.Label {
                visible: !Desktop.phone
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                Layout.leftMargin: Kirigami.Units.largeSpacing
                text: grid.hoveredName || " "
                elide: Text.ElideRight
                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                font: Kirigami.Theme.smallFont
            }
        }
    }
}
