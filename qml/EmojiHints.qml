import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// The strip above the composer with emoji for the word being typed.
// After ":" it's a lookup (":serce", ":joy"); otherwise a gentle offer.
QQC2.Control {
    id: hints

    // what to suggest for; starts with ":" for a lookup
    property string word: ""
    readonly property bool lookup: word.startsWith(":")
    readonly property var items: word ? EmojiModel.suggest(lookup ? word.slice(1) : word, lookup ? 10 : 6) : []
    property int current: 0

    signal chosen(string emoji)

    function acceptCurrent() {
        if (items.length === 0)
            return false;
        chosen(items[Math.min(current, items.length - 1)].emoji);
        return true;
    }
    function move(step) {
        if (items.length)
            current = (current + step + items.length) % items.length;
    }

    onWordChanged: current = 0
    visible: items.length > 0
    padding: Kirigami.Units.smallSpacing
    topPadding: 2
    bottomPadding: 2

    contentItem: RowLayout {
        spacing: Kirigami.Units.smallSpacing
        QQC2.Label {
            text: hints.lookup ? qsTr("Emoji:") : "💡"
            color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
            font: Kirigami.Theme.smallFont
        }
        Repeater {
            model: hints.items
            delegate: QQC2.ToolButton {
                required property var modelData
                required property int index
                text: modelData.emoji
                font.family: Settings.ownEmoji ? Settings.emojiFamily(text, true) : Application.font.family
                font.pixelSize: Math.round(Settings.chatPixelSize * 1.4)
                // the emoji's own width: the style works a button's out of
                // Latin letters, which the Fluent font hasn't got
                implicitWidth: font.pixelSize * 1.1 + Kirigami.Units.largeSpacing * 2
                highlighted: index === hints.current
                // Breeze draws nothing for a highlighted flat button: the
                // choice made with the arrows gets its own frame
                Rectangle {
                    z: -0.5
                    anchors.fill: parent
                    visible: parent.highlighted
                    radius: Kirigami.Units.cornerRadius
                    color: Qt.alpha(Kirigami.Theme.highlightColor, 0.3)
                    border.width: 1
                    border.color: Kirigami.Theme.highlightColor
                }
                // the strip shows only while the message field has focus: a
                // button taking it on press hid the strip, and itself, before
                // the release, so a click never landed
                focusPolicy: Qt.NoFocus
                onClicked: hints.chosen(modelData.emoji)
                QQC2.ToolTip.text: modelData.name + (modelData.shortcode ? "  :" + modelData.shortcode + ":" : "")
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
        }
        // how to use the strip, in both modes: without ":" Enter still sends
        QQC2.Label {
            Layout.fillWidth: true
            // (a phone has none of these keys: tapped)
            text: Desktop.phone ? "" : hints.lookup ? qsTr("Tab/Enter inserts, ←/→ selects, ↓ lets go, Esc closes")
                               : qsTr("Tab replaces the word, ←/→ selects, ↓ lets go, Esc closes")
            color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
            font: Kirigami.Theme.smallFont
            elide: Text.ElideRight
        }
    }
}
