import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import Kmessaging

// the reaction chips under a bubble: click yours to take it back, another
// to add the same one
// a Row, not a Flow: its implicit width is known, so the column under a
// short bubble widens for several chips instead of cutting them off
Row {
    id: bar

    required property var message

    // the theme read once for all chips (see MessageDelegate)
    readonly property color themeBackground: Kirigami.Theme.backgroundColor
    readonly property color themeHighlight: Kirigami.Theme.highlightColor
    readonly property color themeText: Kirigami.Theme.textColor

    spacing: Kirigami.Units.smallSpacing
    visible: message.reaction_counts && message.reaction_counts.length > 0

    Repeater {
        model: bar.message.reaction_counts || []

        delegate: QQC2.AbstractButton {
            id: chip
            required property var modelData

            // the padding places the emoji inside the pill: without it the
            // content sat at the top left, half outside the drawn outline
            leftPadding: Kirigami.Units.smallSpacing * 1.5
            rightPadding: leftPadding
            topPadding: 2
            bottomPadding: 2
            implicitWidth: leftPadding + rightPadding + row.implicitWidth
            implicitHeight: topPadding + bottomPadding + row.implicitHeight
            hoverEnabled: true

            background: Rectangle {
                radius: height / 2
                // opaque: the pill overlaps the bubble's edge
                color: chip.modelData.mine ? Qt.tint(bar.themeBackground, Qt.alpha(bar.themeHighlight, 0.35)) : bar.themeBackground
                border.color: chip.modelData.mine ? bar.themeHighlight : Qt.alpha(bar.themeText, 0.15)
                border.width: 1
            }

            contentItem: Row {
                id: row
                spacing: 2
                Text {
                    color: bar.themeText
                    text: chip.modelData.emoji
                    font.family: Settings.ownEmoji ? Settings.emojiFamily(text, true) : Application.font.family
                    font.pixelSize: Settings.chatPixelSize
                    anchors.verticalCenter: parent.verticalCenter
                }
                Text {
                    color: bar.themeText
                    visible: chip.modelData.count > 1
                    text: chip.modelData.count
                    font.pixelSize: Settings.chatSmallPixelSize
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            QQC2.ToolTip.text: {
                const names = (bar.message.reactions || [])
                    .filter(r => r.emoji === chip.modelData.emoji)
                    .map(r => r.sender.self ? qsTr("You") : (r.sender.name || r.sender.phone));
                const more = chip.modelData.count - names.length;
                return names.join(", ") + (more > 0 ? qsTr(" and %n other(s)", "", more) : "");
            }

            onClicked: Messenger.call("message_react", {
                message_id: bar.message.id,
                emoji: chip.modelData.mine ? "" : chip.modelData.emoji,
                toggle: chip.modelData.emoji
            })
        }
    }
}
