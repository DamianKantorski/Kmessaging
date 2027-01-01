import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// What the app plays on and records from, how loud, with a test of each: the
// upper part of the Sound page. Loaded by url when that is shown: it starts Qt Multimedia, and what it tests ends with it.
ColumnLayout {
    id: page
    spacing: Kirigami.Units.smallSpacing

    Component.onDestruction: AudioDevices.stopTests()

    component DeviceBox: QQC2.ComboBox {
        id: box
        property string chosen
        signal picked(string id)
        Layout.fillWidth: true
        textRole: "name"
        valueRole: "id"
        currentIndex: Math.max(0, model.findIndex(d => d.id === chosen))
        onActivated: index => {
            box.picked(model[index].id);
            currentIndex = Qt.binding(() => Math.max(0, box.model.findIndex(d => d.id === box.chosen)));
        }
    }

    component VolumeRow: RowLayout {
        id: row
        property real volume
        signal moved(real to)
        Layout.fillWidth: true
        QQC2.Label { text: qsTr("Volume:") }
        QQC2.Slider {
            Layout.fillWidth: true
            value: row.volume
            onMoved: row.moved(value)
        }
        QQC2.Label {
            text: Math.round(row.volume * 100) + "%"
            Layout.minimumWidth: Kirigami.Units.gridUnit * 2.5
        }
    }

    Kirigami.Heading {
        level: 4
        text: qsTr("Playing")
    }
    Kirigami.Separator { Layout.fillWidth: true }
    GridLayout {
        columns: Desktop.phone ? 1 : 3
        Layout.fillWidth: true
        Layout.topMargin: Kirigami.Units.smallSpacing
        QQC2.Label { text: qsTr("Play on:") }
        DeviceBox {
            model: AudioDevices.outputs
            chosen: AudioDevices.output
            onPicked: id => AudioDevices.output = id
        }
        QQC2.Button {
            icon.name: "media-playback-start"
            text: qsTr("Test")
            onClicked: AudioDevices.testOutput()
        }
    }
    VolumeRow {
        volume: AudioDevices.volume
        onMoved: to => AudioDevices.volume = to
    }

    Kirigami.Heading {
        level: 4
        text: qsTr("Recording")
        Layout.topMargin: Kirigami.Units.largeSpacing
    }
    Kirigami.Separator { Layout.fillWidth: true }
    GridLayout {
        columns: Desktop.phone ? 1 : 3
        Layout.fillWidth: true
        Layout.topMargin: Kirigami.Units.smallSpacing
        QQC2.Label { text: qsTr("Microphone:") }
        DeviceBox {
            model: AudioDevices.inputs
            chosen: AudioDevices.input
            onPicked: id => AudioDevices.input = id
        }
        QQC2.Button {
            icon.name: AudioDevices.listening ? "media-playback-stop" : "audio-input-microphone"
            text: AudioDevices.listening ? qsTr("Stop") : qsTr("Test")
            onClicked: AudioDevices.listening ? AudioDevices.stopInput() : AudioDevices.testInput()
        }
    }
    VolumeRow {
        volume: AudioDevices.inputVolume
        onMoved: to => AudioDevices.inputVolume = to
    }
    RowLayout {
        Layout.fillWidth: true
        QQC2.Label { text: qsTr("Level:") }
        ProgressLine {
            Layout.fillWidth: true
            value: AudioDevices.level
            enabled: AudioDevices.listening
        }
    }
    QQC2.Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        readonly property bool bad: AudioDevices.result === "silent" || AudioDevices.result === "failed"
        text: AudioDevices.listening ? qsTr("Say something; you will hear it in a moment.")
            : AudioDevices.result === "ok" ? (AudioDevices.playing ? qsTr("This is what the microphone heard.") : qsTr("The microphone works."))
            : AudioDevices.result === "silent" ? qsTr("No sound from the microphone. Check that it is connected and not muted.")
            : AudioDevices.result === "failed" ? qsTr("The microphone can't be used")
            : qsTr("The test records five seconds and plays them back. Nothing is kept.")
        color: bad ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.textColor
    }
}
