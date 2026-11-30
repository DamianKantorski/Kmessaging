import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import WhatevrKde

// the reaction chips under a bubble: click yours to take it back, another
// to add the same one
Flow {
    id: bar

    required property var message

    spacing: Kirigami.Units.smallSpacing
    visible: message.reaction_counts && message.reaction_counts.length > 0

    Repeater {
        model: bar.message.reaction_counts || []

        delegate: QQC2.AbstractButton {
            id: chip
            required property var modelData

            implicitWidth: row.implicitWidth + Kirigami.Units.largeSpacing
            implicitHeight: row.implicitHeight + Kirigami.Units.smallSpacing
            hoverEnabled: true

            background: Rectangle {
                radius: height / 2
                color: chip.modelData.mine ? Qt.alpha(Kirigami.Theme.highlightColor, 0.35) : Kirigami.Theme.alternateBackgroundColor
                border.color: chip.modelData.mine ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.15)
                border.width: 1
            }

            contentItem: Row {
                id: row
                spacing: 2
                QQC2.Label {
                    text: chip.modelData.emoji
                }
                QQC2.Label {
                    visible: chip.modelData.count > 1
                    text: chip.modelData.count
                    font: Kirigami.Theme.smallFont
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            QQC2.ToolTip.text: {
                const names = (bar.message.reactions || [])
                    .filter(r => r.emoji === chip.modelData.emoji)
                    .map(r => r.sender.self ? qsTr("Ty") : (r.sender.name || r.sender.phone));
                const more = chip.modelData.count - names.length;
                return names.join(", ") + (more > 0 ? qsTr(" i %1 innych").arg(more) : "");
            }

            onClicked: Client.call("message_react", {
                message_id: bar.message.id,
                emoji: chip.modelData.mine ? "" : chip.modelData.emoji
            })
        }
    }
}
