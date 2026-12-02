import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import WhatevrKde

// the input at the bottom of a chat: text, attachments, reply and edit
QQC2.Control {
    id: composer

    property var replyTo: null
    property var editing: null
    property var attachments: []   // local paths
    property bool asDocument: false
    property bool readOnly: false
    property alias text: input.text

    signal submitted(string text)
    signal edited()
    signal typed()

    function focusInput() { input.forceActiveFocus() }

    // emoji: at the cursor, from the picker or a hint
    function insertEmoji(e) {
        input.insert(input.cursorPosition, e);
        focusInput();
    }
    // the word an emoji hint is for (":query" for a lookup), "" for none
    property string dismissedHint: ""
    readonly property string hintWord: {
        if (!Settings.emojiHints || composer.readOnly || !input.activeFocus)
            return "";
        const w = EmojiModel.hintWord(input.text.substring(0, input.cursorPosition));
        return w === dismissedHint ? "" : w;
    }
    function applyHint(e) {
        const cur = input.cursorPosition;
        if (hints.lookup) {
            // ":serce" becomes the heart
            const start = cur - composer.hintWord.length;
            input.remove(start, cur);
            input.insert(start, e);
        } else {
            // "kocham" stays and gets its heart
            input.insert(cur, " " + e);
        }
        EmojiModel.markUsed(e);
        dismissedHint = "";
        focusInput();
    }

    function addFiles(paths) {
        const a = attachments.slice();
        for (const p of paths)
            if (p && a.indexOf(p) < 0)
                a.push(p);
        attachments = a;
        focusInput();
    }

    function startEdit(message) {
        replyTo = null;
        editing = message;
        input.text = message.text;
        input.cursorPosition = input.length;
        focusInput();
    }

    function clearAll() {
        input.clear();
        replyTo = null;
        editing = null;
        attachments = [];
        asDocument = false;
    }

    function submit() {
        const t = input.text.trim();
        if (!t && attachments.length === 0)
            return;
        submitted(t);
    }

    padding: Kirigami.Units.smallSpacing
    background: Rectangle {
        color: Kirigami.Theme.backgroundColor
        Kirigami.Separator {
            anchors.top: parent.top
            width: parent.width
        }
    }

    FileDialog {
        id: fileDialog
        title: qsTr("Wybierz pliki do wysłania")
        fileMode: FileDialog.OpenFiles
        onAccepted: composer.addFiles(selectedFiles.map(u => Desktop.localPath(u)))
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        // replying to / editing
        RowLayout {
            visible: !!composer.replyTo || !!composer.editing
            Layout.fillWidth: true
            Rectangle {
                width: 3
                Layout.fillHeight: true
                color: Kirigami.Theme.highlightColor
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                QQC2.Label {
                    text: composer.editing ? qsTr("Edycja wiadomości")
                        : composer.replyTo ? qsTr("Odpowiedź dla: %1").arg(composer.replyTo.from_me ? qsTr("siebie")
                                              : (composer.replyTo.sender.name || composer.replyTo.sender.phone)) : ""
                    font.weight: Font.DemiBold
                    color: Kirigami.Theme.highlightColor
                }
                QQC2.Label {
                    text: composer.editing ? composer.editing.text : composer.replyTo ? (composer.replyTo.text || composer.replyTo.fallback) : ""
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    Layout.fillWidth: true
                    color: Kirigami.Theme.disabledTextColor
                    textFormat: Text.PlainText
                }
            }
            QQC2.ToolButton {
                icon.name: "dialog-close"
                display: QQC2.AbstractButton.IconOnly
                text: qsTr("Anuluj")
                onClicked: {
                    if (composer.editing)
                        input.clear();
                    composer.replyTo = null;
                    composer.editing = null;
                }
            }
        }

        // files waiting to go
        Flow {
            visible: composer.attachments.length > 0
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            Repeater {
                model: composer.attachments
                delegate: Kirigami.Chip {
                    required property string modelData
                    required property int index
                    text: modelData.split("/").pop()
                    icon.name: Desktop.mimeOf(modelData).replace("/", "-")
                    closable: true
                    checkable: false
                    onRemoved: {
                        const a = composer.attachments.slice();
                        a.splice(index, 1);
                        composer.attachments = a;
                    }
                }
            }
            QQC2.CheckBox {
                text: qsTr("Wyślij jako plik (bez kompresji)")
                checked: composer.asDocument
                onToggled: composer.asDocument = checked
            }
        }

        EmojiHints {
            id: hints
            Layout.fillWidth: true
            word: composer.hintWord
            onChosen: e => composer.applyHint(e)
        }

        RowLayout {
            Layout.fillWidth: true

            QQC2.ToolButton {
                icon.name: "mail-attachment"
                display: QQC2.AbstractButton.IconOnly
                text: qsTr("Załącz pliki")
                enabled: !composer.readOnly && !composer.editing
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: fileDialog.open()
            }

            QQC2.ToolButton {
                id: emojiButton
                icon.name: "face-smile"
                display: QQC2.AbstractButton.IconOnly
                text: qsTr("Emotki")
                enabled: !composer.readOnly
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: emojiPicker.opened ? emojiPicker.close() : emojiPicker.open()
                EmojiPicker {
                    id: emojiPicker
                    y: -height - Kirigami.Units.smallSpacing
                    onPicked: e => composer.insertEmoji(e)
                    onClosed: composer.focusInput()
                }
            }

            QQC2.ScrollView {
                Layout.fillWidth: true
                Layout.maximumHeight: Kirigami.Units.gridUnit * 8
                QQC2.TextArea {
                    id: input
                    enabled: !composer.readOnly
                    placeholderText: composer.readOnly ? qsTr("Nie możesz pisać w tym czacie")
                                   : composer.attachments.length ? qsTr("Dodaj podpis…") : qsTr("Napisz wiadomość…")
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    persistentSelection: true
                    background: Item {}
                    font.pixelSize: Settings.chatPixelSize
                    // KDE's spell checking (Sonnet): misspellings underlined,
                    // suggestions and the language in the context menu
                    Kirigami.SpellCheck.enabled: Settings.spellcheck && !composer.readOnly
                    onTextChanged: if (length > 0 && activeFocus) composer.typed()
                    Keys.onPressed: event => {
                        // the emoji hints get the keys they need first
                        if (hints.visible) {
                            const enter = event.key === Qt.Key_Return || event.key === Qt.Key_Enter;
                            if ((event.key === Qt.Key_Tab) || (enter && hints.lookup)) {
                                event.accepted = hints.acceptCurrent();
                                if (event.accepted)
                                    return;
                            } else if (hints.lookup && event.key === Qt.Key_Right) {
                                hints.move(1); event.accepted = true; return;
                            } else if (hints.lookup && event.key === Qt.Key_Left) {
                                hints.move(-1); event.accepted = true; return;
                            } else if (event.key === Qt.Key_Escape) {
                                composer.dismissedHint = composer.hintWord; event.accepted = true; return;
                            }
                        }
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                && !(event.modifiers & Qt.ShiftModifier)) {
                            event.accepted = true;
                            composer.submit();
                        } else if (event.key === Qt.Key_Escape && (composer.editing || composer.replyTo)) {
                            event.accepted = true;
                            if (composer.editing)
                                input.clear();
                            composer.editing = null;
                            composer.replyTo = null;
                        } else if (event.key === Qt.Key_Up && input.length === 0) {
                            event.accepted = true;
                            composer.edited();
                        } else if (event.matches(StandardKey.Paste)) {
                            const img = Desktop.clipboardImageToFile();
                            if (img) {
                                event.accepted = true;
                                composer.addFiles([img]);
                            }
                        }
                    }
                }
            }

            QQC2.ToolButton {
                icon.name: composer.editing ? "dialog-ok-apply" : "document-send"
                display: QQC2.AbstractButton.IconOnly
                text: composer.editing ? qsTr("Zapisz") : qsTr("Wyślij")
                enabled: !composer.readOnly && (input.text.trim().length > 0 || composer.attachments.length > 0)
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: composer.submit()
            }
        }
    }
}
