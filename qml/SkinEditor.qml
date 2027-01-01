import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// A skin made by hand: the parts of the app down the left, the mixer for the
// one chosen, a small picture of the app beside it, and the app itself in the
// same colours. Nothing is kept until "Save".
QQC2.ApplicationWindow {
    id: editor

    title: name !== "" ? qsTr("Edit the skin “%1”").arg(name) : qsTr("New skin")
    width: Kirigami.Units.gridUnit * (Desktop.phone ? 22 : 58)
    height: Kirigami.Units.gridUnit * (Desktop.phone ? 44 : 38)
    minimumWidth: Kirigami.Units.gridUnit * (Desktop.phone ? 15 : 44)
    minimumHeight: Kirigami.Units.gridUnit * 28
    // (Android gives a dialog the size it asks for, a window the whole screen)
    flags: Qt.platform.os === "android" ? Qt.Window : Qt.Dialog
    color: Kirigami.Theme.backgroundColor

    // the skin it began with, and its name when that one is being changed
    property string base: ""
    property string name: ""
    property var draft: ({})
    readonly property var shown: Skins.colorsOf(draft)
    property string current: "accent"
    readonly property bool automatic: (draft[current] ?? "") === ""
    // earlier drafts, for undo; and what the last one was for
    property var before: []
    property string lastKey: ""
    // a phone: the picture above, under it the parts, or the mixer for the
    // one tapped
    property bool mixing: false
    function back() {
        if (Desktop.phone && mixing)
            mixing = false;
        else
            close();
    }
    property double lastAt: 0

    // needed: a colour the rest is worked out from
    readonly property var parts: [
        {key: "window", name: qsTr("Window and panels"), needed: true},
        {key: "view", name: qsTr("Fields and lists"), needed: true},
        {key: "text", name: qsTr("Text"), needed: true},
        {key: "accent", name: qsTr("Accent, selection"), needed: true},
        {key: "ownBubble", name: qsTr("My bubbles")},
        {key: "otherBubble", name: qsTr("Others' bubbles")},
        {key: "header", name: qsTr("Headers")},
        {key: "button", name: qsTr("Buttons")},
        {key: "dim", name: qsTr("Less important text")},
        {key: "accentText", name: qsTr("Text on the accent")},
        {key: "link", name: qsTr("Links")},
        {key: "positive", name: qsTr("Success")},
        {key: "neutral", name: qsTr("Warning")},
        {key: "negative", name: qsTr("Error")}
    ]
    readonly property var part: parts.find(p => p.key === current)

    function edit(id, skinName) {
        base = id;
        name = skinName;
        nameField.text = skinName;
        draft = Skins.draftOf(id);
        before = [];
        mixing = false;
        show();
        raise();
        requestActivate();
    }
    function set(key, value) {
        // one step back for a whole drag of a slider
        const now = Date.now();
        if (key !== lastKey || now - lastAt > 800)
            before = before.concat([draft]).slice(-100);
        lastKey = key;
        lastAt = now;
        const d = Object.assign({}, draft);
        d[key] = value;
        draft = d;
    }
    function undo() {
        if (before.length === 0)
            return;
        draft = before[before.length - 1];
        before = before.slice(0, -1);
        lastKey = "";
    }
    function save() {
        tryOn.stop();
        const id = Skins.saveDraft(nameField.text, draft, base, name !== "");
        if (id === "")
            return;
        Skins.active = id;
        close();
    }

    onDraftChanged: tryOn.restart()
    // the app itself, a moment after the last change: its colours go through
    // a file, too slow for every step of a slider. Not while its text could
    // not be read, this window's included
    Timer {
        id: tryOn
        interval: 120
        onTriggered: {
            if (!wholeApp.checked)
                Skins.endPreview();
            else if ((editor.shown.readable ?? 0) >= 2)
                Skins.preview(editor.draft);
        }
    }
    onClosing: {
        tryOn.stop();
        Skins.endPreview();
    }
    Component.onDestruction: Skins.endPreview()

    Shortcut { sequences: [StandardKey.Cancel, StandardKey.Close, "Back"]; onActivated: editor.back() }
    Shortcut { sequences: [StandardKey.Undo]; onActivated: editor.undo() }
    Shortcut { sequences: [StandardKey.Save]; onActivated: editor.save() }

    footer: KeyboardSpace {}
    header: PhoneBar {
        title: editor.mixing ? editor.part.name : editor.title
        backIcon: editor.mixing ? "go-previous" : "dialog-cancel"
        onBack: editor.back()
        QQC2.ToolButton {
            icon.name: "edit-undo"
            display: QQC2.AbstractButton.IconOnly
            text: qsTr("Undo")
            enabled: editor.before.length > 0
            onClicked: editor.undo()
        }
        QQC2.Button {
            highlighted: true
            text: qsTr("Save")
            enabled: nameField.text.trim() !== ""
            onClicked: editor.save()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        spacing: Kirigami.Units.largeSpacing

        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columnSpacing: Kirigami.Units.largeSpacing
            rowSpacing: Kirigami.Units.largeSpacing

            // ------------------------------------------------ the parts
            QQC2.ScrollView {
                visible: !Desktop.phone || !editor.mixing
                Layout.row: Desktop.phone ? 1 : 0
                Layout.column: 0
                Layout.fillHeight: true
                Layout.fillWidth: Desktop.phone
                Layout.preferredWidth: Kirigami.Units.gridUnit * 13
                QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff
                ListView {
                    id: list
                    model: editor.parts
                    currentIndex: editor.parts.findIndex(p => p.key === editor.current)
                    keyNavigationEnabled: false
                    delegate: QQC2.ItemDelegate {
                        id: item
                        required property var modelData
                        readonly property bool auto: (editor.draft[modelData.key] ?? "") === ""
                        width: ListView.view.width
                        highlighted: !Desktop.phone && editor.current === modelData.key
                        onClicked: {
                            editor.current = modelData.key;
                            editor.mixing = true;
                        }
                        text: modelData.name
                        contentItem: RowLayout {
                            Rectangle {
                                Layout.preferredWidth: Kirigami.Units.gridUnit * 1.4
                                Layout.preferredHeight: width
                                radius: width / 2
                                color: editor.shown[item.modelData.key] ?? "transparent"
                                border.width: 1
                                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.35)
                            }
                            ColumnLayout {
                                spacing: 0
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    text: item.modelData.name
                                    color: item.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                                }
                                QQC2.Label {
                                    visible: item.auto
                                    text: qsTr("matched by itself")
                                    font: Kirigami.Theme.smallFont
                                    opacity: 0.7
                                    color: item.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                                }
                            }
                        }
                    }
                }
            }

            // ------------------------------------------------ the mixer
            Flickable {
                visible: !Desktop.phone || editor.mixing
                Layout.row: Desktop.phone ? 1 : 0
                Layout.column: Desktop.phone ? 0 : 1
                Layout.fillHeight: true
                Layout.fillWidth: Desktop.phone
                Layout.preferredWidth: Kirigami.Units.gridUnit * 17
                Layout.maximumWidth: Desktop.phone ? -1 : Kirigami.Units.gridUnit * 17
                contentWidth: width
                contentHeight: mixer.implicitHeight
                interactive: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                clip: true
            ColumnLayout {
                id: mixer
                width: parent.width
                spacing: Kirigami.Units.smallSpacing
                Kirigami.Heading {
                    visible: !Desktop.phone // (in the bar above)
                    level: 4
                    text: editor.part.name
                }
                ColorMixer {
                    Layout.fillWidth: true
                    color: editor.shown[editor.current] ?? "black"
                    onEdited: c => editor.set(editor.current, c.toString())
                }
                QQC2.Button {
                    visible: !editor.part.needed
                    enabled: !editor.automatic
                    text: qsTr("Match it by itself")
                    icon.name: "edit-undo"
                    onClicked: editor.set(editor.current, "")
                    QQC2.ToolTip.text: qsTr("Worked out from the window, the text and the accent")
                    QQC2.ToolTip.visible: hovered
                }
                Kirigami.Separator { Layout.fillWidth: true; Layout.topMargin: Kirigami.Units.smallSpacing }
                QQC2.CheckBox {
                    text: qsTr("3D bubbles")
                    checked: editor.draft.style === 1
                    onToggled: editor.set("style", checked ? 1 : 0)
                }
                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Label { text: qsTr("Round corners:") }
                    QQC2.Slider {
                        Layout.fillWidth: true
                        from: 0.2
                        to: 1.25
                        value: editor.draft.rounding ?? 1.25
                        onMoved: editor.set("rounding", value)
                    }
                }
            }
            }

            // ------------------------------------------------ the picture
            ColumnLayout {
                Layout.row: 0
                Layout.column: Desktop.phone ? 0 : 2
                Layout.fillWidth: true
                Layout.fillHeight: !Desktop.phone
                Layout.preferredHeight: Desktop.phone ? Kirigami.Units.gridUnit * 11 : -1
                spacing: Kirigami.Units.smallSpacing
                SkinPreview {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: editor.shown.window !== undefined
                    c: editor.shown.window !== undefined ? editor.shown : Skins.colorsOf(Skins.draftOf(""))
                    style: editor.draft.style ?? 0
                    rounding: editor.draft.rounding ?? 1.25
                    current: editor.current
                    onPicked: key => {
                        editor.current = key;
                        editor.mixing = true;
                    }
                }
                QQC2.Label {
                    visible: !Desktop.phone
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Click a part of the picture to choose its colour.")
                    font: Kirigami.Theme.smallFont
                    opacity: 0.75
                }
                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    readonly property bool textBad: (editor.shown.readable ?? 21) < 4.5
                    visible: textBad || (editor.shown.accentReadable ?? 21) < 3
                    type: Kirigami.MessageType.Warning
                    text: (editor.shown.readable ?? 21) < 2
                          ? qsTr("The text can hardly be told from its background. The app does not show these colours until it can be read.")
                          : textBad ? qsTr("The text stands out little from its background and will be hard to read.")
                          : qsTr("The text on the accent stands out little and will be hard to read.")
                }
            }
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: Skins.error !== ""
            type: Kirigami.MessageType.Error
            text: Skins.error
        }

        GridLayout {
            visible: !Desktop.phone || !editor.mixing
            Layout.fillWidth: true
            columns: Desktop.phone ? 1 : 99
            QQC2.Label { visible: !Desktop.phone; text: qsTr("Name:") }
            QQC2.TextField {
                id: nameField
                Layout.fillWidth: Desktop.phone
                Layout.preferredWidth: Kirigami.Units.gridUnit * 14
                placeholderText: qsTr("Name of the skin")
                maximumLength: 60
                onAccepted: editor.save()
            }
            QQC2.CheckBox {
                id: wholeApp
                checked: true
                text: qsTr("Show in the whole app")
                onToggled: tryOn.restart()
            }
            Item { visible: !Desktop.phone; Layout.fillWidth: true }
            QQC2.Button {
                visible: !Desktop.phone
                text: qsTr("Undo")
                icon.name: "edit-undo"
                enabled: editor.before.length > 0
                onClicked: editor.undo()
            }
            QQC2.Button {
                visible: !Desktop.phone
                text: qsTr("Cancel")
                icon.name: "dialog-cancel"
                onClicked: editor.close()
            }
            QQC2.Button {
                visible: !Desktop.phone
                text: qsTr("Save")
                icon.name: "document-save"
                enabled: nameField.text.trim() !== ""
                onClicked: editor.save()
            }
        }
    }
}
