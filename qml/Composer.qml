import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// the input at the bottom of a chat: text, attachments, reply and edit
QQC2.Control {
    id: composer

    property var replyTo: null
    property var editing: null
    property var attachments: []   // local paths
    property bool asDocument: false
    // Outbox.Quality for these files: the default from the settings, or
    // picked here for this send
    property int quality: Settings.mediaQuality
    property string chatId: ""
    // a photo or video among the files: only then quality matters
    // two or more of them: they can go as one album
    readonly property int mediaCount: attachments.filter(p => /^(image|video)\//.test(Desktop.mimeOf(p)) && Desktop.mimeOf(p) !== "image/gif").length
    // more files than this fold into one line, opened by a click
    // (on a phone always one: the chat has to stay in sight)
    readonly property int fewFiles: Desktop.phone ? 0 : 4
    property bool filesOpen: false
    // how they go: on a phone under a button as well, its choices said in
    // the line of the files
    property bool optionsOpen: false
    readonly property bool optionsShown: attachments.length > 0 && (!Desktop.phone || optionsOpen)
    readonly property string optionsSaid: asLink ? qsTr("As a link (Gofile)")
        : asDocument ? qsTr("As a file")
        : [mediaCount > 1 && Settings.groupMedia ? qsTr("Album") : "",
           hasMedia ? [qsTr("Standard"), qsTr("HD"), qsTr("Original")][quality] : ""].filter(s => s !== "").join(" · ")
    onAttachmentsChanged: {
        if (attachments.length <= fewFiles)
            filesOpen = false;
        if (attachments.length === 0)
            optionsOpen = false;
        askTakes();
    }
    readonly property bool hasMedia: attachments.some(p => /^(image|video)\//.test(Desktop.mimeOf(p)))
    // the files go to Gofile, a link to them into the chat (FileLinks)
    property bool asLink: false
    property string linkPassword: ""
    // typed, not made here
    property bool linkPasswordOwn: false
    function linkFiles(on) {
        if (on && !Settings.linksExplained) {
            linkExplained.open();
            return;
        }
        asLink = on;
        if (on && linkPassword === "")
            linkPassword = FileLinks.newPassword();
    }
    OnDemand {
        id: linkExplained
        what: PromptBox {
            maximumWidth: Kirigami.Units.gridUnit * 28
            title: qsTr("Files as a link")
            subtitle: qsTr("The files go to Gofile (gofile.io), a service of its own, without an account; the chat gets a link to them. Whoever has the link can download them, and Gofile can read them, also when the chat itself is encrypted: lock them with a password to keep it out. It sees your IP address. It deletes the files after ten days without a download; you can delete them earlier in Settings, Storage.")
            standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
            onAccepted: {
                Settings.linksExplained = true;
                composer.linkFiles(true);
            }
        }
    }
    // what kinds of files the chat takes ({image: [types], ..., file}),
    // as its network says; null while that isn't known: then nothing is held back
    property var takes: null
    property string takesOf: ""
    // how large they may be, in bytes, where the network says: {video: 25000000, ...}
    property var sizes: ({})
    function askTakes() {
        if (attachments.length === 0 || takesOf === chatId || chatId === "")
            return;
        const chat = chatId, service = Messenger.serviceOf(chat);
        takesOf = chat;
        if (!Bridges.client(service)) {
            // Telegram and Session: any
            const all = ["*/*"];
            takes = {image: all, video: all, audio: all, file: all};
            sizes = {};
            return;
        }
        takes = null;
        Messenger.callOn(service, "chat_takes", {chat_id: chat}, (res, err) => {
            if (composer.takesOf !== chat)
                return;
            composer.takes = err ? null : res.kinds;
            composer.sizes = err ? {} : res.sizes || {};
            if (err)
                composer.takesOf = ""; // asked again with the next file
        });
    }
    onChatIdChanged: { takes = null; sizes = {}; takesOf = ""; askTakes(); }
    // a file as it would go: a photo or a video is converted if it must be
    function kindOf(path, document) {
        const major = Desktop.mimeOf(path).split("/")[0];
        return !document && (major === "image" || major === "video" || major === "audio") ? major : "file";
    }
    function taken(path, document) {
        if (!takes)
            return true;
        const kind = kindOf(path, document), k = takes[kind];
        if (!k)
            return false;
        const mime = Desktop.mimeOf(path);
        return kind !== "audio" || k.some(m => m === "*/*" || m === mime || m === mime.split("/")[0] + "/*");
    }
    readonly property bool documentsTaken: !takes || !!takes.file
    onDocumentsTakenChanged: if (!documentsTaken) asDocument = false
    // those the network would refuse
    readonly property var refused: takes === null ? [] : attachments.filter(p => !taken(p, asDocument))

    // larger than the network takes: a photo or a video is made smaller
    // (Outbox), unless it is to go as it is or is too long for that
    readonly property var large: asLink ? [] : attachments.filter(p => {
        const most = sizes[kindOf(p, asDocument)] || 0;
        return most > 0 && Desktop.fileSize(p) > most;
    })
    onLargeChanged: {
        for (const p of large)
            if (kindOf(p, false) === "video")
                Outbox.askLength(p);
    }
    function shrinks(path) {
        const kind = kindOf(path, false);
        return (kind === "image" && Desktop.mimeOf(path) !== "image/gif")
            || (kind === "video" && !Outbox.tooLong(sizes.video || 0, Outbox.lengths[path] || 0));
    }
    readonly property var tooLarge: large.filter(p => asDocument || quality === Outbox.Original || !shrinks(p))
    // in the limit's own megabytes (of 1000 or 1024), so that the two compare
    function inMegabytes(bytes, most) {
        const n = bytes / (most % 1048576 === 0 ? 1048576 : 1000000);
        return qsTr("%1 MB").arg(Number(n).toLocaleString(Qt.locale(), "f", n < 100 && n % 1 !== 0 ? 1 : 0));
    }
    function largeSaid() {
        const path = (tooLarge.length > 0 ? tooLarge : large)[0];
        if (!path)
            return "";
        const most = sizes[kindOf(path, asDocument)], network = displayOf(Messenger.serviceOf(chatId));
        const limit = inMegabytes(most, most), size = inMegabytes(Desktop.fileSize(path), most), name = path.split("/").pop();
        if (tooLarge.length === 0)
            return kindOf(path, false) === "video"
                ? qsTr("%1 takes files up to %2. The video (%3) will be made smaller, down to SD if need be.").arg(network).arg(limit).arg(size)
                : qsTr("%1 takes files up to %2. The photo (%3) will be made smaller.").arg(network).arg(limit).arg(size);
        if (shrinks(path))
            return qsTr("%1 takes files up to %2. %3 has %4 and will not go as it is.").arg(network).arg(limit).arg(name).arg(size);
        return kindOf(path, false) === "video"
            ? qsTr("%1 takes files up to %2. %3 (%4) is too long to fit, even in SD.").arg(network).arg(limit).arg(name).arg(size)
            : qsTr("%1 takes files up to %2. %3 (%4) is too large.").arg(network).arg(limit).arg(name).arg(size);
    }

    property bool readOnly: false
    property alias text: input.text

    // of linked chats: the networks an answer can go to ({chat, name, service,
    // here}); chatId is the one it goes to
    property var targets: []
    signal targetPicked(string chat)

    signal submitted(string text)
    signal edited()
    signal typed()

    function displayOf(service) {
        const b = Bridges.client(service);
        return b ? b.display : service === "telegram" ? "Telegram" : "Session";
    }

    function focusInput() { input.forceActiveFocus() }
    // after a picker: a phone's keyboard is not asked for by it
    function backToInput() {
        if (!Desktop.phone)
            focusInput();
    }

    // Telegram's own: stickers and GIFs from its library, voice messages
    readonly property bool telegram: chatId.startsWith("tg:")
    // a sticker or GIF from the picker; nothing to upload
    function sendLibraryItem(item) {
        const p = Object.assign({chat_id: composer.chatId, key: Messenger.newKey()}, item);
        if (composer.replyTo)
            p.reply_to = composer.replyTo.id;
        Messenger.call("send_media", p);
        composer.replyTo = null;
        backToInput();
    }
    // the microphone: a voice message, sent when stopped
    readonly property bool voiceAvailable: chatId !== ""
    readonly property bool voiceMode: voiceAvailable && !composer.readOnly && !composer.editing
                                      && input.length === 0 && input.preeditText.length === 0 && composer.attachments.length === 0
    VoiceRecorder {
        id: recorder
        onRecordingChanged: Messenger.call("chat_typing", {chat_id: composer.chatId, recording: recording})
        onFinished: (path, ms, wave) => {
            // a slip of the finger
            if (ms < 700)
                return;
            // Telegram's with its waveform from here; WhatsApp's daemon works
            // out its own
            const p = composer.telegram
                ? {chat_id: composer.chatId, kind: "voice_note", path: path,
                   duration: Math.round(ms / 1000), waveform: wave, key: Messenger.newKey()}
                : {chat_id: composer.chatId, path: path, voice: true, duration: Math.max(1, Math.round(ms / 1000)), key: Messenger.newKey()};
            if (composer.replyTo)
                p.reply_to = composer.replyTo.id;
            Messenger.call("send_media", p);
            composer.replyTo = null;
        }
    }

    // emoji: at the cursor, from the picker or a hint
    function insertEmoji(e) {
        input.insert(input.cursorPosition, e);
        backToInput();
    }
    // the word an emoji hint is for (":query" for a lookup), "" for none
    property string dismissedHint: ""
    // hints follow typing: the cursor where the last keystroke left it.
    // Moved elsewhere (arrows, a click) it passes words by without a strip
    // taking the arrows; ↓ lets go of the word being typed too
    property int hintCursor: -1
    readonly property string hintWord: {
        if (Desktop.phone || !Settings.emojiHints || composer.readOnly || !input.activeFocus
                || input.cursorPosition !== hintCursor)
            return "";
        const w = EmojiModel.hintWord(input.text.substring(0, input.cursorPosition));
        return w === dismissedHint ? "" : w;
    }
    function releaseHint() {
        hintCursor = -1;
    }
    function applyHint(e) {
        // the word typed so far ("serc", or ":serce" for a lookup) becomes the emoji
        const cur = input.cursorPosition;
        const start = cur - composer.hintWord.length;
        input.remove(start, cur);
        input.insert(start, e);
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

    // the clipboard's files, or its picture (a screenshot), added to the
    // message; false when it holds neither
    function pasteFiles(): bool {
        let files = Desktop.clipboardFiles();
        if (files.length === 0) {
            const picture = Desktop.clipboardImageToFile();
            files = picture ? [picture] : [];
        }
        if (files.length > 0)
            addFiles(files);
        return files.length > 0;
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
        asLink = false;
        linkPassword = "";
        linkPasswordOwn = false;
        quality = Qt.binding(() => Settings.mediaQuality);
    }

    function submit() {
        // the word a phone's keyboard still holds; some hand it over only
        // later, and it is sent all the same
        const at = input.cursorPosition;
        const whole = input.text.slice(0, at) + input.preeditText + input.text.slice(at);
        Qt.inputMethod.commit();
        const t = (input.text.length < whole.length ? whole : input.text).trim();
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
        title: qsTr("Choose files to send")
        fileMode: FileDialog.OpenFiles
        onAccepted: composer.addFiles(selectedFiles.map(u => Desktop.localPath(u)))
    }

    // pictures and films from the phone's gallery or camera
    property bool asked: false
    function ask(open) {
        asked = true;
        if (!open()) {
            asked = false;
            root.showError(qsTr("There is no app for that on this phone"));
        }
    }
    Connections {
        target: Desktop
        enabled: composer.asked
        function onFilesPicked(paths, shot) {
            composer.asked = false;
            composer.addFiles(paths);
        }
    }

    // the emoji hints float just above the composer, over the empty strip the
    // transcript keeps under its newest bubble (hintRoom)
    // the strip's own height (a button plus its 2 px paddings), the gap
    // between it and the composer, and a gap above it
    // (on a phone the keyboard has the emoji and offers them itself)
    readonly property real hintRoom: Desktop.phone ? 0 : hintProbe.implicitHeight + 4 + Kirigami.Units.smallSpacing * 3
    QQC2.ToolButton {
        id: hintProbe
        visible: false
        text: "🙂"
        font.pixelSize: Math.round(Settings.chatPixelSize * 1.4)
    }
    EmojiHints {
        id: hints
        z: 10
        x: composer.leftPadding
        width: Math.min(implicitWidth, composer.availableWidth)
        y: -height - Kirigami.Units.smallSpacing
        word: composer.hintWord
        onChosen: e => composer.applyHint(e)
        background: Rectangle {
            radius: Kirigami.Units.cornerRadius * 2
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.15)
        }
    }

    // The style's spell checker (an Instantiator inside the TextArea) guesses
    // the language of every sentence, and to guess it loads the dictionary
    // of each installed language, kept for the life of the program: 320 MB
    // here. One language unless the user asks for the guessing.
    Connections {
        id: spellHook
        target: null
        ignoreUnknownSignals: true
        function onObjectChanged() { composer.tameSpellcheck() }
    }
    function tameSpellcheck() {
        const h = spellHook.target ? spellHook.target.object : null;
        if (h && "autoDetectLanguageDisabled" in h)
            h.autoDetectLanguageDisabled = !Settings.spellAutoLanguage;
    }
    Connections {
        target: Settings
        function onTypingChanged() { composer.tameSpellcheck() }
    }
    Component.onCompleted: {
        for (let i = 0; i < input.data.length; ++i) {
            const o = input.data[i];
            if (o && "object" in o && "asynchronous" in o && "active" in o) {
                spellHook.target = o;
                break;
            }
        }
        tameSpellcheck();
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
                    text: composer.editing ? qsTr("Editing message")
                        : composer.replyTo ? qsTr("Replying to %1").arg(composer.replyTo.from_me ? qsTr("yourself")
                                              : (composer.replyTo.sender.name || composer.replyTo.sender.phone)) : ""
                    font.weight: Font.DemiBold
                    color: Kirigami.Theme.highlightColor
                }
                QQC2.Label {
                    text: composer.editing ? composer.editing.text : composer.replyTo ? (composer.replyTo.text || composer.replyTo.fallback) : ""
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    Layout.fillWidth: true
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    textFormat: Text.PlainText
                }
            }
            QQC2.ToolButton {
                icon.name: "dialog-close"
                display: QQC2.AbstractButton.IconOnly
                text: qsTr("Cancel")
                onClicked: {
                    if (composer.editing)
                        input.clear();
                    composer.replyTo = null;
                    composer.editing = null;
                }
            }
        }

        // files waiting to go: many of them as one line, the list on demand
        RowLayout {
            visible: composer.attachments.length > composer.fewFiles
            Layout.fillWidth: true
            Kirigami.Icon {
                source: composer.mediaCount === composer.attachments.length ? "image-png" : "mail-attachment"
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Layout.preferredWidth
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                QQC2.Label {
                    Layout.fillWidth: true
                    elide: composer.attachments.length === 1 ? Text.ElideMiddle : Text.ElideRight
                    textFormat: Text.PlainText
                    text: composer.attachments.length === 1 ? composer.attachments[0].split("/").pop()
                        : composer.mediaCount === composer.attachments.length
                        ? qsTr("%n photo(s) and video(s)", "", composer.attachments.length)
                        : qsTr("%n file(s)", "", composer.attachments.length)
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: Desktop.phone && text !== ""
                    elide: Text.ElideRight
                    text: composer.optionsSaid
                    font: Kirigami.Theme.smallFont
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                }
            }
            QQC2.ToolButton {
                visible: Desktop.phone
                display: QQC2.AbstractButton.IconOnly
                icon.name: "configure"
                text: qsTr("How they are sent")
                checkable: true
                checked: composer.optionsOpen
                onToggled: composer.optionsOpen = checked
            }
            QQC2.ToolButton {
                visible: composer.attachments.length > 1
                display: Desktop.phone ? QQC2.AbstractButton.IconOnly : QQC2.AbstractButton.TextBesideIcon
                text: composer.filesOpen ? qsTr("Hide the list") : qsTr("Show the list")
                icon.name: composer.filesOpen ? "arrow-down" : "arrow-up"
                onClicked: composer.filesOpen = !composer.filesOpen
            }
            QQC2.ToolButton {
                display: Desktop.phone ? QQC2.AbstractButton.IconOnly : QQC2.AbstractButton.TextBesideIcon
                text: qsTr("Remove all")
                icon.name: "edit-delete-remove"
                onClicked: composer.attachments = []
            }
        }
        // (no more than a third of the window: it scrolls)
        QQC2.ScrollView {
            id: filesView
            visible: composer.attachments.length > 0 && (composer.attachments.length <= composer.fewFiles || composer.filesOpen)
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? Math.min(filesFlow.implicitHeight, Math.max(Kirigami.Units.gridUnit * 6, composer.Window.height / 3)) : 0
            contentWidth: availableWidth
            QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff
            Flow {
                id: filesFlow
                width: filesView.availableWidth
                spacing: Kirigami.Units.smallSpacing
                Repeater {
                    model: filesView.visible ? composer.attachments : []
                    delegate: Kirigami.Chip {
                        required property string modelData
                        required property int index
                        text: modelData.split("/").pop()
                        icon.name: Desktop.mimeIcon(Desktop.mimeOf(modelData))
                        closable: true
                        checkable: false
                        onRemoved: {
                            const a = composer.attachments.slice();
                            a.splice(index, 1);
                            composer.attachments = a;
                        }
                    }
                }
            }
        }
        // larger than the network takes: what becomes of it, and the way round
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: composer.large.length > 0 && composer.refused.length === 0
            type: composer.tooLarge.length > 0 ? Kirigami.MessageType.Warning : Kirigami.MessageType.Information
            text: composer.largeSaid()
            actions: [
                Kirigami.Action {
                    visible: composer.tooLarge.some(p => composer.shrinks(p))
                    text: qsTr("Make it smaller")
                    icon.name: "zoom-out"
                    onTriggered: {
                        composer.asDocument = false;
                        if (composer.quality === Outbox.Original)
                            composer.quality = Outbox.High;
                    }
                },
                Kirigami.Action {
                    visible: composer.tooLarge.length > 0
                    text: qsTr("Send as a link (Gofile)")
                    icon.name: "link"
                    onTriggered: {
                        composer.optionsOpen = true;
                        composer.linkFiles(true);
                    }
                }
            ]
        }
        Flow {
            visible: composer.optionsShown && !composer.asLink && (composer.documentsTaken || composer.hasMedia)
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            QQC2.CheckBox {
                visible: composer.mediaCount > 1 && !composer.asDocument && !composer.asLink
                text: qsTr("Together, as an album")
                checked: Settings.groupMedia
                onToggled: Settings.groupMedia = checked
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                QQC2.ToolTip.text: qsTr("Up to ten in one. The other side sees an album on Telegram, WhatsApp and Session, and in Messenger's chats that are not encrypted.")
            }
            QQC2.CheckBox {
                visible: !composer.asLink && composer.documentsTaken
                text: qsTr("Send as a file (uncompressed)")
                checked: composer.asDocument
                onToggled: composer.asDocument = checked
            }
            RowLayout {
                visible: composer.hasMedia && !composer.asDocument && !composer.asLink
                QQC2.Label { text: qsTr("Quality:") }
                QQC2.ComboBox {
                    model: [qsTr("Standard"), qsTr("HD"), qsTr("Original")]
                    currentIndex: composer.quality
                    onActivated: index => composer.quality = index
                    QQC2.ToolTip.visible: hovered && !popup.visible // (it would cover the list)
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                    QQC2.ToolTip.text: qsTr("Standard: photos up to 4 MP, videos 720p. HD: photos up to 12 MP, videos 1080p. Original: files as they are, videos only moved to MP4.")
                }
            }
        }

        // as a link instead, locked with a password or not
        Flow {
            visible: composer.optionsShown
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            QQC2.CheckBox {
                height: Math.max(implicitHeight, lockBox.implicitHeight)
                text: qsTr("Send as a link (Gofile)")
                checked: composer.asLink
                onToggled: {
                    composer.linkFiles(checked);
                    // (not before what it means has been read)
                    checked = Qt.binding(() => composer.asLink);
                }
            }
            RowLayout {
                visible: composer.asLink
                QQC2.Label { text: qsTr("Lock:") }
                QQC2.ComboBox {
                    id: lockBox
                    model: [qsTr("None"), "7z (AES-256)", "ZIP (AES-256)"]
                    currentIndex: Settings.linkLock
                    onActivated: index => Settings.linkLock = index
                    QQC2.ToolTip.visible: hovered && !popup.visible // (it would cover the list)
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                    QQC2.ToolTip.text: qsTr("The files in an archive only the password opens. 7z hides their names too; in a ZIP these can be seen. On Windows either needs 7-Zip or WinRAR.")
                }
            }
            RowLayout {
                visible: composer.asLink
                QQC2.Label { text: qsTr("Compression:") }
                QQC2.ComboBox {
                    model: [qsTr("None"), qsTr("Fast"), qsTr("Normal"), qsTr("Best")]
                    currentIndex: Settings.linkLevel
                    onActivated: index => Settings.linkLevel = index
                    QQC2.ToolTip.visible: hovered && !popup.visible // (it would cover the list)
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                    QQC2.ToolTip.text: qsTr("Documents, text and programs get smaller, the better the slower. Photos, videos and archives would not: they go as they are. Without a lock the files go in an ordinary ZIP.")
                }
            }
            QQC2.CheckBox {
                visible: composer.asLink
                height: Math.max(implicitHeight, lockBox.implicitHeight)
                text: qsTr("Don't upload the same files again")
                checked: Settings.linkReuse
                onToggled: Settings.linkReuse = checked
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                QQC2.ToolTip.text: qsTr("Files that are on Gofile already, sent from here and locked the same way, are known by what is in them: the link they have goes into the chat, with its password. Deleted in Settings, Storage, they are gone for everyone who got that link.")
            }
            RowLayout {
                visible: composer.asLink && Settings.linkLock > 0
                QQC2.Label { text: qsTr("Password:") }
                QQC2.TextField {
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 13
                    font.family: "monospace"
                    text: composer.linkPassword
                    onTextEdited: {
                        composer.linkPassword = text;
                        composer.linkPasswordOwn = true;
                    }
                    inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase | Qt.ImhSensitiveData
                }
                QQC2.ToolButton {
                    icon.name: "view-refresh"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Another password")
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: {
                        composer.linkPassword = FileLinks.newPassword();
                        composer.linkPasswordOwn = false;
                    }
                }
            }
            QQC2.CheckBox {
                visible: composer.asLink && Settings.linkLock > 0
                height: Math.max(implicitHeight, lockBox.implicitHeight)
                text: qsTr("Password in the message")
                checked: Settings.linkTellPassword
                onToggled: Settings.linkTellPassword = checked
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                QQC2.ToolTip.text: qsTr("On: it stands under the link, and only Gofile is kept out. Off: you are shown it once the link is sent, to pass on some other way.")
            }
        }

        // files being prepared (scaled, converted) before they go, or going to
        // Gofile
        RowLayout {
            id: preparingRow
            readonly property var state: Outbox.preparing[composer.chatId] ?? FileLinks.sending[composer.chatId] ?? null
            visible: state !== null
            Layout.fillWidth: true
            QQC2.Label {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                text: !preparingRow.state ? ""
                    : preparingRow.state.stage === "check" ? qsTr("Checking %1…").arg(preparingRow.state.name)
                    : preparingRow.state.stage === "pack" ? qsTr("Packing %1…").arg(preparingRow.state.name)
                    : preparingRow.state.stage === "lock" ? qsTr("Locking %1…").arg(preparingRow.state.name)
                    : preparingRow.state.stage === "upload" ? qsTr("Uploading %1 to Gofile…").arg(preparingRow.state.name)
                    : preparingRow.state.count > 1
                        // (a phone has no room for the names, its own inventions mostly)
                        ? Desktop.phone ? qsTr("Preparing %1 of %2…").arg(preparingRow.state.index + 1).arg(preparingRow.state.count)
                        : qsTr("Preparing %1 (%2 of %3)…").arg(preparingRow.state.name).arg(preparingRow.state.index + 1).arg(preparingRow.state.count)
                        : Desktop.phone ? qsTr("Preparing…") : qsTr("Preparing %1…").arg(preparingRow.state.name)
            }
            // a plain bar like the app's download ones: the desktop style's
            // ProgressBar came out 0 px high here
            Rectangle {
                id: track
                readonly property real fraction: preparingRow.state ? preparingRow.state.fraction : -1
                Layout.preferredWidth: Kirigami.Units.gridUnit * (Desktop.phone ? 7 : 10)
                Layout.preferredHeight: Math.round(Kirigami.Units.smallSpacing * 1.5)
                radius: height / 2
                color: Qt.alpha(Kirigami.Theme.textColor, 0.15)
                clip: true
                Rectangle {
                    height: parent.height
                    radius: parent.radius
                    color: Kirigami.Theme.highlightColor
                    width: track.fraction >= 0 ? parent.width * track.fraction : parent.width / 4
                    // unknown progress (probing, a photo): a moving segment
                    NumberAnimation on x {
                        running: track.fraction < 0 && preparingRow.visible
                        from: -track.width / 4
                        to: track.width
                        duration: 1200
                        loops: Animation.Infinite
                    }
                    Binding on x {
                        when: track.fraction >= 0
                        value: 0
                    }
                }
            }
            QQC2.Label {
                visible: !!preparingRow.state && preparingRow.state.fraction >= 0
                text: preparingRow.state ? Math.round(preparingRow.state.fraction * 100) + "%" : ""
                Layout.minimumWidth: Kirigami.Units.gridUnit * 2
                horizontalAlignment: Text.AlignRight
            }
            QQC2.ToolButton {
                icon.name: "dialog-cancel"
                display: QQC2.AbstractButton.IconOnly
                text: qsTr("Cancel sending")
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: text
                onClicked: {
                    if (Outbox.preparing[composer.chatId])
                        Outbox.cancel(composer.chatId);
                    else
                        FileLinks.cancel(composer.chatId);
                }
            }
        }

        RowLayout {
            spacing: Desktop.phone ? 0 : Kirigami.Units.smallSpacing
            Layout.fillWidth: true

            QQC2.ToolButton {
                id: attachButton
                // (a phone has no room beside the recording)
                visible: !(Desktop.phone && recorder.recording)
                icon.name: "mail-attachment"
                display: QQC2.AbstractButton.IconOnly
                text: qsTr("Attach files")
                enabled: !composer.readOnly && !composer.editing
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: {
                    emojiPicker.close();
                    stickerPicker.close();
                    if (Qt.platform.os === "android")
                        attachMenu.open();
                    else
                        fileDialog.open();
                }
                OnDemand {
                    id: attachMenu
                    what: ScaledMenu {
                        y: -implicitHeight
                        QQC2.MenuItem {
                            text: qsTr("Gallery")
                            icon.name: "view-list-icons"
                            onTriggered: composer.ask(() => Desktop.pickMedia())
                        }
                        QQC2.MenuItem {
                            text: qsTr("Files")
                            icon.name: "folder-open"
                            onTriggered: fileDialog.open()
                        }
                    }
                }
            }

            QQC2.ToolButton {
                visible: Qt.platform.os === "android" && !recorder.recording
                icon.name: "camera-photo"
                display: QQC2.AbstractButton.IconOnly
                text: qsTr("Camera")
                enabled: !composer.readOnly && !composer.editing
                onClicked: {
                    stickerPicker.close();
                    cameraMenu.open();
                }
                OnDemand {
                    id: cameraMenu
                    what: ScaledMenu {
                        y: -implicitHeight
                        QQC2.MenuItem {
                            text: qsTr("Take a photo")
                            icon.name: "camera-photo"
                            onTriggered: composer.ask(() => Desktop.shoot(false))
                        }
                        QQC2.MenuItem {
                            text: qsTr("Record a video")
                            icon.name: "camera-video"
                            onTriggered: composer.ask(() => Desktop.shoot(true))
                        }
                    }
                }
            }

            QQC2.ToolButton {
                id: emojiButton
                visible: !Desktop.phone
                icon.name: "face-smile"
                display: QQC2.AbstractButton.IconOnly
                text: qsTr("Emoji")
                enabled: !composer.readOnly
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: emojiPicker.opened ? emojiPicker.close() : emojiPicker.open()
                OnDemand {
                    id: emojiPicker
                    what: EmojiPicker {
                        y: -height - Kirigami.Units.smallSpacing
                        onPicked: e => composer.insertEmoji(e)
                        onClosed: {
                            composer.backToInput();
                            // no hint for what the picker just put in
                            Qt.callLater(composer.releaseHint);
                        }
                    }
                }
            }

            QQC2.ToolButton {
                id: stickerButton
                visible: !(Desktop.phone && recorder.recording)
                icon.name: Desktop.phone ? "gg-sun" : "image-gif"
                display: QQC2.AbstractButton.IconOnly
                text: composer.telegram ? qsTr("Stickers, GIFs and emotes") : qsTr("Emotes")
                enabled: !composer.readOnly && !composer.editing && !recorder.recording
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: {
                    emojiPicker.close();
                    stickerPicker.opened ? stickerPicker.close() : stickerPicker.open();
                }
                OnDemand {
                    id: stickerPicker
                    what: StickerPicker {
                        y: -height - Kirigami.Units.smallSpacing
                        telegram: composer.telegram
                        onPicked: item => composer.sendLibraryItem(item)
                        onEmotePicked: (set, emote) => {
                            Emotes.send(composer.chatId, set, emote, composer.replyTo ? composer.replyTo.id : "");
                            composer.replyTo = null;
                            composer.backToInput();
                        }
                        onClosed: composer.backToInput()
                    }
                }
            }

            // while recording: in place of the text field
            RowLayout {
                visible: recorder.recording
                Layout.fillWidth: true
                Rectangle {
                    width: Kirigami.Units.smallSpacing * 2.5
                    height: width
                    radius: width / 2
                    color: Kirigami.Theme.negativeTextColor
                    SequentialAnimation on opacity {
                        running: recorder.recording
                        loops: Animation.Infinite
                        NumberAnimation { to: 0.25; duration: 600 }
                        NumberAnimation { to: 1; duration: 600 }
                    }
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    elide: Text.ElideRight
                    text: qsTr("Recording %1").arg(Desktop.formatDuration(recorder.durationMs))
                    font.pixelSize: Settings.chatPixelSize
                }
                QQC2.ToolButton {
                    icon.name: "edit-delete"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Discard the recording")
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: recorder.cancel()
                }
            }

            QQC2.ScrollView {
                visible: !recorder.recording
                Layout.fillWidth: true
                Layout.maximumHeight: Kirigami.Units.gridUnit * 8
                QQC2.TextArea {
                    id: input
                    enabled: !composer.readOnly
                    placeholderText: composer.readOnly ? qsTr("You can't send messages to this chat")
                                   : composer.attachments.length ? qsTr("Add a caption…") : qsTr("Type a message…")
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    persistentSelection: true
                    background: Item {}
                    font.pixelSize: Settings.chatPixelSize
                    leftPadding: Desktop.phone ? Kirigami.Units.smallSpacing : undefined
                    rightPadding: Desktop.phone ? Kirigami.Units.smallSpacing : undefined
                    // KDE's spell checking (Sonnet): misspellings underlined,
                    // suggestions and the language in the context menu. The
                    // dictionary is loaded once per language and shared by
                    // every field (Sonnet's speller cache); only the field
                    // being written in runs the highlighter. Not before
                    // something is written: a dictionary takes 20 MB and more
                    property bool written: false
                    Kirigami.SpellCheck.enabled: Settings.spellcheck && !composer.readOnly
                                                 && written && (activeFocus || length > 0)
                    onTextChanged: {
                        if (length > 0)
                            written = true;
                        if (length > 0 && activeFocus)
                            composer.typed();
                        // after the cursor has moved with the text
                        Qt.callLater(() => composer.hintCursor = input.activeFocus ? input.cursorPosition : -1);
                    }
                    // the right Shift held (its key code: 62 under X11 and
                    // Wayland alike), for Right Shift+↑
                    property bool rightShift: false
                    Keys.onReleased: event => {
                        if (event.key === Qt.Key_Shift)
                            rightShift = false;
                    }

                    // The style's context menu asks canPaste and calls
                    // paste(): with a picture in the clipboard (a
                    // screenshot) Paste is there too, and adds it as a
                    // file, as it does files copied in a file manager
                    readonly property bool canPaste: !readOnly && (Desktop.clipboardHasImage || clipboardText.length > 0)
                    property string clipboardText: ""
                    Connections {
                        target: Desktop
                        function onClipboardChanged() { input.clipboardText = Desktop.clipboardText() }
                    }
                    Component.onCompleted: clipboardText = Desktop.clipboardText()
                    function paste() {
                        if (composer.pasteFiles())
                            return;
                        const t = Desktop.clipboardText();
                        if (!t)
                            return;
                        if (selectedText.length > 0)
                            remove(selectionStart, selectionEnd);
                        insert(cursorPosition, t);
                    }
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Shift) {
                            rightShift = event.nativeScanCode === 62;
                            return;
                        }
                        // Right Shift+↑: the emoji picker, for the keyboard
                        // (recently used first, type to search)
                        if (event.key === Qt.Key_Up && rightShift && (event.modifiers & Qt.ShiftModifier)) {
                            event.accepted = true;
                            emojiPicker.need().openForKeys();
                            return;
                        }
                        // the emoji hints get the keys they need first; ←/→
                        // pick an emoji while the strip shows (Esc or ↓ give
                        // them back to the cursor), Shift/Ctrl+arrows still edit
                        if (hints.visible) {
                            const enter = event.key === Qt.Key_Return || event.key === Qt.Key_Enter;
                            if ((event.key === Qt.Key_Tab) || (enter && hints.lookup)) {
                                event.accepted = hints.acceptCurrent();
                                if (event.accepted)
                                    return;
                            } else if (event.key === Qt.Key_Right && !(event.modifiers & (Qt.ShiftModifier | Qt.ControlModifier))) {
                                hints.move(1); event.accepted = true; return;
                            } else if (event.key === Qt.Key_Left && !(event.modifiers & (Qt.ShiftModifier | Qt.ControlModifier))) {
                                hints.move(-1); event.accepted = true; return;
                            } else if (event.key === Qt.Key_Escape) {
                                composer.dismissedHint = composer.hintWord; event.accepted = true; return;
                            } else if (event.key === Qt.Key_Down && !(event.modifiers & (Qt.ShiftModifier | Qt.ControlModifier))) {
                                composer.releaseHint(); event.accepted = true; return;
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
                            if (composer.pasteFiles())
                                event.accepted = true;
                        }
                    }
                }
            }

            // linked chats: the network the answer goes to, picked here
            QQC2.ToolButton {
                id: targetButton
                visible: composer.targets.length > 0 && !composer.editing
                enabled: !recorder.recording
                readonly property var target: composer.targets.find(t => t.chat === composer.chatId) || null
                text: target ? qsTr("Answer on %1").arg(composer.displayOf(target.service)) : qsTr("Pick the network to answer on")
                display: QQC2.AbstractButton.IconOnly
                implicitWidth: targetRow.implicitWidth + Kirigami.Units.smallSpacing * 3
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered && !targetMenu.visible
                onClicked: targetMenu.open()
                RowLayout {
                    id: targetRow
                    anchors.centerIn: parent
                    spacing: 2
                    NetworkIcon {
                        service: targetButton.target ? targetButton.target.service : "linked"
                        Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                        Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                    }
                    Kirigami.Icon {
                        source: "arrow-up"
                        Layout.preferredWidth: Kirigami.Units.iconSizes.small * 0.75
                        Layout.preferredHeight: Layout.preferredWidth
                    }
                }
                ScaledMenu {
                    id: targetMenu
                    // above the button; bound, as its height is only known
                    // once its entries are made, when it first opens
                    parent: targetButton
                    y: -implicitHeight
                    Repeater {
                        model: composer.targets
                        delegate: QQC2.MenuItem {
                            id: targetItem
                            required property var modelData
                            enabled: modelData.here
                            implicitWidth: itemRow.implicitWidth + Kirigami.Units.largeSpacing * 3
                            text: composer.displayOf(modelData.service)
                            onTriggered: composer.targetPicked(modelData.chat)
                            contentItem: RowLayout {
                                id: itemRow
                                opacity: targetItem.enabled ? 1 : 0.45
                                spacing: Kirigami.Units.largeSpacing
                                NetworkIcon {
                                    service: targetItem.modelData.service
                                    Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                                    Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    font.bold: targetItem.modelData.chat === composer.chatId
                                    textFormat: Text.PlainText
                                    text: targetItem.text + " — " + targetItem.modelData.name
                                          + (targetItem.modelData.here ? "" : " (" + qsTr("not available") + ")")
                                }
                            }
                        }
                    }
                }
            }

            // a voice message: the microphone starts it, then it sends it
            QQC2.ToolButton {
                visible: !sendButton.pressed && composer.voiceMode || recorder.recording
                icon.name: recorder.recording ? "document-send" : "audio-input-microphone"
                display: QQC2.AbstractButton.IconOnly
                text: recorder.recording ? qsTr("Send the voice message") : qsTr("Record a voice message")
                QQC2.ToolTip.text: recorder.error || text
                QQC2.ToolTip.visible: hovered || recorder.error !== ""
                onClicked: recorder.recording ? recorder.stop() : recorder.start()
            }

            QQC2.ToolButton {
                id: sendButton
                // (a finger on it holds it there: a phone's keyboard may take
                // the word it holds back for a moment, and the field is empty)
                visible: pressed || !composer.voiceMode && !recorder.recording
                icon.name: composer.editing ? "dialog-ok-apply" : "document-send"
                display: QQC2.AbstractButton.IconOnly
                text: composer.editing ? qsTr("Save") : qsTr("Send")
                enabled: pressed || !composer.readOnly && (input.text.trim().length > 0 || input.preeditText.length > 0 || composer.attachments.length > 0)
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: composer.submit()
            }
        }
    }
}
