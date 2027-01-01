import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// A small picture of the app in a draft's colours (Skins.colorsOf), for the
// skin editor. Every part tells its colour's name when clicked: picked(name).
Rectangle {
    id: root

    required property var c
    property int style: 0
    property real rounding: 1.25
    // the colour being mixed: its parts are outlined
    property string current: ""
    signal picked(string name)

    // (smaller on a phone, where it shares the screen with the mixer)
    readonly property real part: Desktop.phone ? 0.66 : 1
    readonly property int fs: Math.round((Kirigami.Theme.defaultFont.pixelSize > 0 ? Kirigami.Theme.defaultFont.pixelSize : 13) * part)
    readonly property real u: Kirigami.Units.gridUnit * part

    color: c.window
    clip: true
    border.width: 1
    border.color: Qt.alpha(c.text, 0.25)

    // something in a colour that can be clicked
    component Part: Rectangle {
        property string name
        color: root.c[name]
        border.width: root.current === name ? 2 : 0
        border.color: root.c.accent
        TapHandler { onTapped: root.picked(parent.name) }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }
    component Words: Text {
        property string name: "text"
        color: root.c[name]
        font.pixelSize: root.fs
        font.underline: root.current === name
        elide: Text.ElideRight
        TapHandler {
            gesturePolicy: TapHandler.ReleaseWithinBounds
            onTapped: root.picked(parent.name)
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }
    component Bubble: Part {
        id: bubble
        property string text
        property string time
        readonly property color ink: Settings.textOn(color)
        implicitWidth: words.implicitWidth + root.u
        implicitHeight: words.implicitHeight + root.u * 0.7
        radius: Math.min(height / 2, Math.round(root.fs * root.rounding))
        gradient: root.style === 1 ? shading : null
        property Gradient shading: Gradient {
            GradientStop { position: 0; color: Qt.tint(bubble.color, Qt.rgba(1, 1, 1, 0.3)) }
            GradientStop { position: 0.5; color: bubble.color }
            GradientStop { position: 1; color: Qt.tint(bubble.color, Qt.rgba(0, 0, 0, 0.2)) }
        }
        Row {
            id: words
            anchors.centerIn: parent
            spacing: root.u * 0.5
            Text { text: bubble.text; color: bubble.ink; font.pixelSize: root.fs }
            Text {
                anchors.bottom: parent.bottom
                text: bubble.time
                color: Settings.dimTextOn(bubble.color)
                font.pixelSize: root.fs * 0.8
            }
        }
    }

    // (under everything: the window's own colour)
    TapHandler { onTapped: root.picked("window") }

    RowLayout {
        anchors.fill: parent
        anchors.margins: 1
        spacing: 0

        // the chat list
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: parent.width * 0.36
            color: root.c.window
            border.width: root.current === "window" ? 2 : 0
            border.color: root.c.accent
            ColumnLayout {
                anchors.fill: parent
                spacing: 0
                Part {
                    name: "header"
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.u * 2.2
                    Words {
                        anchors.verticalCenter: parent.verticalCenter
                        x: root.u * 0.6
                        text: "Telegram"
                        font.bold: true
                    }
                }
                Part {
                    name: "view"
                    Layout.fillWidth: true
                    Layout.margins: root.u * 0.5
                    Layout.preferredHeight: root.u * 1.6
                    radius: 4
                    border.width: root.current === "view" ? 2 : 1
                    border.color: root.current === "view" ? root.c.accent : Qt.alpha(root.c.text, 0.2)
                    Words {
                        anchors.verticalCenter: parent.verticalCenter
                        x: root.u * 0.5
                        name: "dim"
                        text: qsTr("Search")
                    }
                }
                Repeater {
                    model: [{n: "Ala", t: qsTr("See you at six"), on: true},
                            {n: "Marek", t: qsTr("Thanks!"), on: false},
                            {n: qsTr("Family"), t: qsTr("Photo"), on: false}]
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredHeight: root.u * 2.6
                        color: modelData.on ? root.c.accent : "transparent"
                        border.width: modelData.on && root.current === "accent" ? 2 : 0
                        border.color: root.c.accentText
                        TapHandler { onTapped: root.picked(row.modelData.on ? "accent" : "window") }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            x: root.u * 0.6
                            width: parent.width - 2 * x
                            Words {
                                width: parent.width
                                name: row.modelData.on ? "accentText" : "text"
                                text: row.modelData.n
                                font.bold: true
                            }
                            Words {
                                width: parent.width
                                name: row.modelData.on ? "accentText" : "dim"
                                text: row.modelData.t
                                font.pixelSize: root.fs * 0.9
                            }
                        }
                    }
                }
                Item { Layout.fillHeight: true }
            }
        }
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            color: Qt.alpha(root.c.text, 0.2)
        }

        // the chat
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            Part {
                name: "header"
                Layout.fillWidth: true
                Layout.preferredHeight: root.u * 2.2
                Words {
                    anchors.verticalCenter: parent.verticalCenter
                    x: root.u * 0.6
                    text: "Ala"
                    font.bold: true
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: root.u * 0.7
                spacing: root.u * 0.5
                Bubble { name: "otherBubble"; text: qsTr("How do you like it?"); time: "12:30" }
                Bubble { name: "ownBubble"; text: qsTr("Looks great 👍"); time: "12:31"; Layout.alignment: Qt.AlignRight }
                Words { name: "link"; text: "https://example.org"; font.underline: true }
                RowLayout {
                    spacing: root.u * 0.7
                    Words { name: "positive"; text: "✔ " + qsTr("Sent") }
                    Words { name: "neutral"; text: "● " + qsTr("Waiting") }
                    Words { name: "negative"; text: "✖ " + qsTr("Not sent") }
                }
            }
            Item { Layout.fillHeight: true }
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: root.u * 0.5
                Part {
                    name: "button"
                    Layout.preferredWidth: attach.implicitWidth + root.u
                    Layout.preferredHeight: root.u * 1.8
                    radius: 4
                    border.width: root.current === "button" ? 2 : 1
                    border.color: root.current === "button" ? root.c.accent : Qt.alpha(root.c.text, 0.2)
                    Words { id: attach; anchors.centerIn: parent; text: qsTr("File") }
                }
                Part {
                    name: "view"
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.u * 1.8
                    radius: 4
                    border.width: root.current === "view" ? 2 : 1
                    border.color: root.current === "view" ? root.c.accent : Qt.alpha(root.c.text, 0.2)
                    Words {
                        anchors.verticalCenter: parent.verticalCenter
                        x: root.u * 0.5
                        text: qsTr("Message")
                    }
                }
                Part {
                    name: "accent"
                    Layout.preferredWidth: send.implicitWidth + root.u
                    Layout.preferredHeight: root.u * 1.8
                    radius: 4
                    border.color: root.c.accentText
                    Words { id: send; anchors.centerIn: parent; name: "accentText"; text: qsTr("Send") }
                }
            }
        }
    }
}
