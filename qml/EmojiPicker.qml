import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// A popup grid of emoji: search (Polish or English), groups, recently used.
// Stays open while you pick several; Esc or a click outside closes it.
QQC2.Popup {
    id: picker

    // close after one pick (reactions) or stay for more (composer)
    property bool closeOnPick: false

    signal picked(string emoji)

    width: Kirigami.Units.gridUnit * 22
    height: Kirigami.Units.gridUnit * 20
    padding: Kirigami.Units.smallSpacing
    // kept inside the window: opened from a pane at the right edge it used
    // to run off it
    margins: Kirigami.Units.smallSpacing
    modal: false
    focus: true
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside

    onOpened: {
        search.text = "";
        search.forceActiveFocus();
    }

    function pick(e) {
        EmojiModel.markUsed(e);
        picked(e);
        if (closeOnPick)
            close();
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Kirigami.SearchField {
            // Ctrl+F is the chat's search (ChatPane)
            focusSequences: []
            id: search
            Layout.fillWidth: true
            placeholderText: qsTr("Search emoji (e.g. heart, cat, smile)…")
            onTextChanged: EmojiModel.query = text
            Keys.onReturnPressed: if (grid.count > 0) picker.pick(EmojiModel.data(EmojiModel.index(0, 0), Qt.UserRole + 1))
            Keys.onDownPressed: grid.forceActiveFocus()
        }

        // groups as a row of icon tabs
        Row {
            Layout.fillWidth: true
            visible: search.text.length === 0
            Repeater {
                model: EmojiModel.groups
                delegate: QQC2.ToolButton {
                    required property var modelData
                    width: (picker.availableWidth) / EmojiModel.groups.length
                    text: modelData.icon
                    checkable: true
                    checked: EmojiModel.group === modelData.id && search.text.length === 0
                    onClicked: {
                        EmojiModel.group = modelData.id;
                        grid.positionViewAtBeginning();
                    }
                    QQC2.ToolTip.text: modelData.name
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                }
            }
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
                cellWidth: Math.floor(width / Math.max(1, Math.floor(width / (Kirigami.Units.gridUnit * 2.2))))
                cellHeight: Kirigami.Units.gridUnit * 2.2
                keyNavigationEnabled: true
                Keys.onReturnPressed: if (currentIndex >= 0) picker.pick(currentItem.emojiText)

                delegate: QQC2.ToolButton {
                    required property string emoji
                    required property string name
                    required property string shortcode
                    readonly property string emojiText: emoji
                    width: grid.cellWidth
                    height: grid.cellHeight
                    text: emoji
                    font.pixelSize: Kirigami.Units.gridUnit * 1.3
                    highlighted: GridView.isCurrentItem && grid.activeFocus
                    onHoveredChanged: if (hovered) grid.hoveredName = name + (shortcode ? "  :" + shortcode + ":" : "")
                    onClicked: picker.pick(emoji)
                }

                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 2
                    visible: grid.count === 0
                    text: search.text ? qsTr("Nothing found") : qsTr("Recently used emoji will appear here")
                }
            }
        }

        QQC2.Label {
            Layout.fillWidth: true
            text: grid.hoveredName || " "
            elide: Text.ElideRight
            color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
            font: Kirigami.Theme.smallFont
        }
    }
}
