import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// A colour mixed by hand: a field of saturation and brightness with a strip of
// hues, red/green/blue sliders, and the #rrggbb text. Shows `color`; what the
// user does comes as edited(c), and `color` follows from outside.
ColumnLayout {
    id: root

    property color color: "black"
    signal edited(color c)

    // kept here: grey has no hue and black no saturation, and the handles
    // must not jump to the corner when a colour passes through them
    property real hue: 0
    property real sat: 0
    property real val: 0
    onColorChanged: {
        if (Qt.colorEqual(Qt.hsva(hue, sat, val, 1), color))
            return;
        if (color.hsvValue > 0) {
            if (color.hsvSaturation > 0 && color.hsvHue >= 0)
                hue = color.hsvHue;
            sat = color.hsvSaturation;
        }
        val = color.hsvValue;
    }
    function mix(h, s, v) {
        hue = Math.max(0, Math.min(1, h));
        sat = Math.max(0, Math.min(1, s));
        val = Math.max(0, Math.min(1, v));
        edited(Qt.hsva(hue, sat, val, 1));
    }

    spacing: Kirigami.Units.smallSpacing

    // saturation to the right, brightness up
    Rectangle {
        id: field
        Layout.fillWidth: true
        Layout.preferredHeight: Kirigami.Units.gridUnit * 9
        color: Qt.hsva(root.hue, 1, 1, 1)
        activeFocusOnTab: true
        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("Saturation and brightness")
        Keys.onLeftPressed: root.mix(root.hue, root.sat - 0.02, root.val)
        Keys.onRightPressed: root.mix(root.hue, root.sat + 0.02, root.val)
        Keys.onUpPressed: root.mix(root.hue, root.sat, root.val + 0.02)
        Keys.onDownPressed: root.mix(root.hue, root.sat, root.val - 0.02)
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "white" }
                GradientStop { position: 1; color: "#00ffffff" }
            }
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: "#00000000" }
                GradientStop { position: 1; color: "black" }
            }
        }
        Rectangle {
            x: root.sat * parent.width - width / 2
            y: (1 - root.val) * parent.height - height / 2
            width: Kirigami.Units.gridUnit
            height: width
            radius: width / 2
            color: root.color
            border.width: 2
            border.color: root.val > 0.5 && root.sat < 0.6 ? "black" : "white"
        }
        Rectangle {
            anchors.fill: parent
            color: "transparent"
            border.width: field.activeFocus ? 2 : 1
            border.color: field.activeFocus ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.3)
        }
        MouseArea {
            anchors.fill: parent
            preventStealing: true
            function take(m) { root.mix(root.hue, m.x / width, 1 - m.y / height); }
            onPressed: m => { field.forceActiveFocus(); take(m); }
            onPositionChanged: m => take(m)
        }
    }

    Rectangle {
        id: strip
        Layout.fillWidth: true
        Layout.preferredHeight: Kirigami.Units.gridUnit * 1.2
        activeFocusOnTab: true
        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("Hue")
        Keys.onLeftPressed: root.mix(root.hue - 0.01, root.sat, root.val)
        Keys.onRightPressed: root.mix(root.hue + 0.01, root.sat, root.val)
        border.width: activeFocus ? 2 : 0
        border.color: Kirigami.Theme.highlightColor
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "#ff0000" }
            GradientStop { position: 1 / 6; color: "#ffff00" }
            GradientStop { position: 2 / 6; color: "#00ff00" }
            GradientStop { position: 3 / 6; color: "#00ffff" }
            GradientStop { position: 4 / 6; color: "#0000ff" }
            GradientStop { position: 5 / 6; color: "#ff00ff" }
            GradientStop { position: 1; color: "#ff0000" }
        }
        Rectangle {
            x: root.hue * parent.width - width / 2
            y: -2
            width: 6
            height: parent.height + 4
            radius: 2
            color: "white"
            border.width: 1
            border.color: "black"
        }
        MouseArea {
            anchors.fill: parent
            preventStealing: true
            function take(m) { root.mix(m.x / width, root.sat, root.val); }
            onPressed: m => { strip.forceActiveFocus(); take(m); }
            onPositionChanged: m => take(m)
        }
    }

    GridLayout {
        Layout.fillWidth: true
        columns: 3
        rowSpacing: 0
        Repeater {
            model: [qsTr("Red"), qsTr("Green"), qsTr("Blue")]
            delegate: QQC2.Label {
                required property int index
                required property string modelData
                Layout.row: index
                Layout.column: 0
                text: modelData
            }
        }
        Repeater {
            id: channels
            model: 3
            delegate: QQC2.Slider {
                required property int index
                Layout.row: index
                Layout.column: 1
                Layout.fillWidth: true
                from: 0
                to: 255
                stepSize: 1
                value: Math.round([root.color.r, root.color.g, root.color.b][index] * 255)
                Accessible.name: [qsTr("Red"), qsTr("Green"), qsTr("Blue")][index]
                onMoved: {
                    const p = [root.color.r, root.color.g, root.color.b];
                    p[index] = value / 255;
                    root.edited(Qt.rgba(p[0], p[1], p[2], 1));
                }
            }
        }
        Repeater {
            model: 3
            delegate: QQC2.Label {
                required property int index
                Layout.row: index
                Layout.column: 2
                Layout.minimumWidth: Kirigami.Units.gridUnit * 1.8
                horizontalAlignment: Text.AlignRight
                text: Math.round([root.color.r, root.color.g, root.color.b][index] * 255)
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Rectangle {
            Layout.preferredWidth: Kirigami.Units.gridUnit * 3
            Layout.preferredHeight: hex.implicitHeight
            radius: Kirigami.Units.cornerRadius
            color: root.color
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.3)
        }
        QQC2.TextField {
            id: hex
            Layout.fillWidth: true
            Accessible.name: qsTr("Colour as #rrggbb")
            maximumLength: 7
            font.family: "monospace"
            validator: RegularExpressionValidator { regularExpression: /#?[0-9a-fA-F]{6}/ }
            onTextEdited: if (acceptableInput) root.edited(text.startsWith("#") ? text : "#" + text)
            // (typing must not be overwritten by what it means)
            Binding on text {
                when: !hex.activeFocus
                value: root.color.toString()
                restoreMode: Binding.RestoreNone
            }
        }
    }
}
