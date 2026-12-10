import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// Ustawienia: wallpaper, text size, UI scale, bubble colours, typing aids.
// Everything applies at once and is saved by Settings (C++).
Kirigami.Dialog {
    id: dialog

    title: qsTr("Settings")
    preferredWidth: Kirigami.Units.gridUnit * 38
    preferredHeight: Math.min(root.height - Kirigami.Units.gridUnit * 4, Kirigami.Units.gridUnit * 40)
    standardButtons: Kirigami.Dialog.Close
    padding: Kirigami.Units.largeSpacing

    FileDialog {
        id: wallpaperDialog
        title: qsTr("Choose a background picture")
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.webp *.avif)")]
        onAccepted: Settings.customBackground = Desktop.localPath(selectedFile)
    }

    ColorDialog {
        id: colorDialog
        property bool own: true
        title: own ? qsTr("Colour of my bubbles") : qsTr("Colour of others' bubbles")
        onAccepted: {
            if (own)
                Settings.ownBubble = selectedColor;
            else
                Settings.otherBubble = selectedColor;
        }
    }

    // a row of colour swatches, "Motyw" first and "Inny…" last
    component SwatchRow: Flow {
        id: row
        property bool own: true
        readonly property color current: own ? Settings.ownBubble : Settings.otherBubble
        function set(c) {
            if (own)
                Settings.ownBubble = c;
            else
                Settings.otherBubble = c;
        }
        spacing: Kirigami.Units.smallSpacing
        Layout.fillWidth: true

        QQC2.Button {
            text: qsTr("Theme")
            checkable: true
            checked: !row.current.valid
            onClicked: Settings.useThemeBubble(row.own)
            QQC2.ToolTip.text: qsTr("Colours from the current Plasma colour scheme")
            QQC2.ToolTip.visible: hovered
        }
        Repeater {
            model: Settings.bubblePresets()
            delegate: QQC2.AbstractButton {
                required property var modelData
                width: Kirigami.Units.gridUnit * 1.8
                height: width
                checkable: true
                checked: row.current.valid && Qt.colorEqual(row.current, modelData.color)
                onClicked: row.set(modelData.color)
                QQC2.ToolTip.text: modelData.name
                QQC2.ToolTip.visible: hovered
                background: Rectangle {
                    radius: width / 2
                    color: modelData.color
                    border.width: parent.checked ? 3 : 1
                    border.color: parent.checked ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.25)
                }
            }
        }
        QQC2.Button {
            text: qsTr("Other…")
            icon.name: "color-picker"
            onClicked: {
                colorDialog.own = row.own;
                colorDialog.selectedColor = row.current.valid ? row.current : "#d9fdd3";
                colorDialog.open();
            }
        }
    }

    // two sample bubbles in the chosen colours
    component Preview: Rectangle {
        id: preview
        radius: Kirigami.Units.cornerRadius
        color: Kirigami.Theme.backgroundColor
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.15)
        implicitHeight: col.implicitHeight + Kirigami.Units.largeSpacing * 2
        clip: true
        Image {
            anchors.fill: parent
            visible: Settings.backgroundSource.toString() !== ""
            source: Settings.backgroundSource
            fillMode: Settings.backgroundTiled ? Image.Tile : Image.PreserveAspectCrop
            sourceSize.width: Settings.backgroundTiled
                ? (Settings.tileLogicalWidth > 0 ? Settings.tileLogicalWidth : Settings.tileDecodeWidth) : 0
            opacity: Settings.backgroundOpacity
        }
        ColumnLayout {
            id: col
            anchors.fill: parent
            anchors.margins: Kirigami.Units.largeSpacing
            Repeater {
                model: [{mine: false, text: qsTr("Hi! How do you like the new look? 🙂")},
                        {mine: true, text: qsTr("Looks great, thanks 👍")}]
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool custom: modelData.mine ? Settings.ownBubble.valid : Settings.otherBubble.valid
                    readonly property color bg: modelData.mine
                        ? (Settings.ownBubble.valid ? Settings.ownBubble : Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(Kirigami.Theme.highlightColor, 0.28)))
                        : (Settings.otherBubble.valid ? Settings.otherBubble : Kirigami.Theme.alternateBackgroundColor)
                    Layout.alignment: modelData.mine ? Qt.AlignRight : Qt.AlignLeft
                    radius: Kirigami.Units.cornerRadius * 2
                    color: bg
                    border.width: 1
                    border.color: Qt.alpha(Kirigami.Theme.textColor, 0.08)
                    implicitWidth: lbl.implicitWidth + Kirigami.Units.largeSpacing * 2
                    implicitHeight: lbl.implicitHeight + Kirigami.Units.smallSpacing * 3
                    QQC2.Label {
                        id: lbl
                        anchors.centerIn: parent
                        text: modelData.text
                        font.pixelSize: Settings.chatPixelSize
                        color: parent.custom ? Settings.textOn(parent.bg) : Kirigami.Theme.textColor
                    }
                }
            }
        }
    }

    // the dialog scrolls its content itself (a ScrollView of our own here
    // would sit inside the dialog's and the wheel would go to the outer one)
    // the dialog sizes itself to its content's implicit width, and a wrapped
    // label's is its whole text on one line: a fixed one here instead
    Item {
        implicitWidth: Kirigami.Units.gridUnit * 36
        implicitHeight: form.implicitHeight

        ColumnLayout {
            id: form
            width: parent.width - Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.smallSpacing

            QQC2.Label { text: qsTr("Preview:"); Layout.topMargin: Kirigami.Units.smallSpacing }
            Preview {
                Layout.fillWidth: true
            }

            // ---------------------------------------------------- wallpaper
            Kirigami.Heading {
                level: 4
                text: qsTr("Chat background")
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            Kirigami.Separator { Layout.fillWidth: true }

            QQC2.Label { text: qsTr("Background:"); Layout.topMargin: Kirigami.Units.smallSpacing }
            Flow {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing
                Repeater {
                    model: Settings.backgrounds()
                    delegate: QQC2.AbstractButton {
                        required property var modelData
                        width: Kirigami.Units.gridUnit * 5
                        height: Kirigami.Units.gridUnit * 4.4
                        checkable: true
                        checked: Settings.background === modelData.id
                        onClicked: Settings.background = modelData.id
                        background: Rectangle {
                            radius: Kirigami.Units.cornerRadius
                            color: Kirigami.Theme.backgroundColor
                            border.width: parent.checked ? 3 : 1
                            border.color: parent.checked ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.2)
                            clip: true
                            Image {
                                anchors.fill: parent
                                anchors.margins: parent.border.width
                                anchors.bottomMargin: Kirigami.Units.gridUnit * 1.2
                                source: modelData.source
                                fillMode: Image.Tile
                                // the tile shrunk to ~0.6 so the thumbnail shows its pattern
                                sourceSize.width: Math.round(modelData.tileWidth * 0.6)
                            }
                        }
                        contentItem: Item {
                            QQC2.Label {
                                anchors.bottom: parent.bottom
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: modelData.name
                                font: Kirigami.Theme.smallFont
                            }
                        }
                    }
                }
                QQC2.AbstractButton {
                    width: Kirigami.Units.gridUnit * 5
                    height: Kirigami.Units.gridUnit * 4.4
                    checkable: true
                    checked: Settings.background === "custom"
                    onClicked: wallpaperDialog.open()
                    background: Rectangle {
                        radius: Kirigami.Units.cornerRadius
                        color: Kirigami.Theme.backgroundColor
                        border.width: parent.checked ? 3 : 1
                        border.color: parent.checked ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.2)
                        clip: true
                        Image {
                            anchors.fill: parent
                            anchors.margins: parent.border.width
                            anchors.bottomMargin: Kirigami.Units.gridUnit * 1.2
                            visible: Settings.customBackground !== ""
                            source: Settings.customBackground ? Desktop.fileUrl(Settings.customBackground) : ""
                            fillMode: Image.PreserveAspectCrop
                            sourceSize.width: 200
                        }
                    }
                    contentItem: Item {
                        Kirigami.Icon {
                            anchors.centerIn: parent
                            anchors.verticalCenterOffset: -Kirigami.Units.gridUnit * 0.5
                            visible: Settings.customBackground === ""
                            source: "document-open"
                            width: Kirigami.Units.iconSizes.medium
                            height: width
                        }
                        QQC2.Label {
                            anchors.bottom: parent.bottom
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: qsTr("Own…")
                            font: Kirigami.Theme.smallFont
                        }
                    }
                }
            }

            // an own picture: a pattern to repeat, or a photo to fill with
            RowLayout {
                visible: Settings.background === "custom"
                Layout.fillWidth: true
                QQC2.Label { text: qsTr("Own picture:") }
                QQC2.RadioButton {
                    text: qsTr("Tiles")
                    checked: Settings.customTiled
                    onToggled: if (checked) Settings.customTiled = true
                }
                QQC2.RadioButton {
                    text: qsTr("Fill (crop)")
                    checked: !Settings.customTiled
                    onToggled: if (checked) Settings.customTiled = false
                }
                Item { Layout.fillWidth: true }
                QQC2.Button {
                    text: qsTr("Change…")
                    icon.name: "document-open"
                    onClicked: wallpaperDialog.open()
                }
            }

            QQC2.Label { text: qsTr("Background intensity:"); Layout.topMargin: Kirigami.Units.smallSpacing }
            RowLayout {
                Layout.fillWidth: true
                enabled: Settings.background !== "none"
                QQC2.Slider {
                    Layout.fillWidth: true
                    from: 0.1
                    to: 1
                    stepSize: 0.05
                    value: Settings.backgroundOpacity
                    onMoved: Settings.backgroundOpacity = value
                }
                QQC2.Label {
                    text: Math.round(Settings.backgroundOpacity * 100) + "%"
                    Layout.minimumWidth: Kirigami.Units.gridUnit * 2.5
                }
            }

            // ------------------------------------------------- text and scale
            Kirigami.Heading {
                level: 4
                text: qsTr("Text and scale")
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            Kirigami.Separator { Layout.fillWidth: true }

            QQC2.Label { text: qsTr("Chat text size:"); Layout.topMargin: Kirigami.Units.smallSpacing }
            RowLayout {
                Layout.fillWidth: true
                QQC2.Slider {
                    Layout.fillWidth: true
                    from: 0.7
                    to: 2.0
                    stepSize: 0.05
                    value: Settings.fontScale
                    onMoved: Settings.fontScale = value
                }
                QQC2.Label {
                    text: Math.round(Settings.fontScale * 100) + "%"
                    Layout.minimumWidth: Kirigami.Units.gridUnit * 2.5
                }
                QQC2.ToolButton {
                    icon.name: "edit-undo"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Reset to 100%")
                    enabled: Settings.fontScale !== 1
                    onClicked: Settings.fontScale = 1
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                }
            }

            QQC2.Label { text: qsTr("Interface scale:"); Layout.topMargin: Kirigami.Units.smallSpacing }
            RowLayout {
                Layout.fillWidth: true
                QQC2.ToolButton {
                    icon.name: "zoom-out"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Zoom out (Ctrl+−)")
                    onClicked: Settings.zoomOut()
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                }
                QQC2.Label {
                    text: Math.round(Settings.uiScale * 100) + "%"
                    horizontalAlignment: Text.AlignHCenter
                    Layout.minimumWidth: Kirigami.Units.gridUnit * 2.5
                }
                QQC2.ToolButton {
                    icon.name: "zoom-in"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Zoom in (Ctrl++)")
                    onClicked: Settings.zoomIn()
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                }
                QQC2.ToolButton {
                    icon.name: "zoom-original"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("100% (Ctrl+0)")
                    enabled: Settings.uiScale !== 1
                    onClicked: Settings.zoomReset()
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                }
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("In the window: Ctrl + mouse wheel, Ctrl + plus / minus, Ctrl + 0.")
                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                font: Kirigami.Theme.smallFont
            }

            // --------------------------------------------------- bubble colours
            Kirigami.Heading {
                level: 4
                text: qsTr("Bubble colours")
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            Kirigami.Separator { Layout.fillWidth: true }

            QQC2.Label { text: qsTr("My messages:"); Layout.topMargin: Kirigami.Units.smallSpacing }
            SwatchRow {
                Layout.fillWidth: true
                own: true
            }
            QQC2.Label { text: qsTr("Others' messages:"); Layout.topMargin: Kirigami.Units.smallSpacing }
            SwatchRow {
                Layout.fillWidth: true
                own: false
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("The colour of text, times and links adapts to stay readable on the chosen colour.")
                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                font: Kirigami.Theme.smallFont
            }

            RowLayout {
                Layout.topMargin: Kirigami.Units.smallSpacing
                QQC2.Label { text: qsTr("Pictures beside bubbles:") }
                QQC2.ComboBox {
                    model: [qsTr("None"), qsTr("Others'"), qsTr("Others' and mine")]
                    currentIndex: Settings.bubbleAvatars
                    onActivated: index => Settings.bubbleAvatars = index
                }
            }

            RowLayout {
                Layout.topMargin: Kirigami.Units.smallSpacing
                QQC2.Label { text: qsTr("Link previews:") }
                QQC2.ComboBox {
                    model: [qsTr("Only from the sender"), qsTr("Also fetched from known sites"), qsTr("Also fetched from any site")]
                    currentIndex: Settings.linkPreviews
                    onActivated: index => Settings.linkPreviews = index
                }
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("A link without a preview from the sender's app can get one fetched by Kmessaging: a picture and a title from the site. The site then sees your IP address when the message shows up, even if you don't open the link. Known sites: YouTube, Facebook, Instagram, TikTok, X, Reddit, Vimeo, Spotify, Wikipedia, GitHub.")
                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                font: Kirigami.Theme.smallFont
            }

            // ------------------------------------------------------- sending media
            Kirigami.Heading {
                level: 4
                text: qsTr("Sending photos and videos")
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            RowLayout {
                QQC2.Label { text: qsTr("Default quality:") }
                QQC2.ComboBox {
                    model: [qsTr("Standard"), qsTr("HD"), qsTr("Original")]
                    currentIndex: Settings.mediaQuality
                    onActivated: index => Settings.mediaQuality = index
                }
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Standard: photos up to 4 MP, videos 720p. HD: photos up to 12 MP, videos 1080p. Original: files as they are, videos only moved to MP4. Photos and videos already within the limit go untouched. The quality can also be changed when sending.")
                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                font: Kirigami.Theme.smallFont
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                Component.onCompleted: Outbox.probeVideoEncoder()
                // the encoders that work here, tried in this order
                readonly property var names: ({
                    "NVENC": "NVIDIA NVENC", "QSV": "Intel Quick Sync (QSV)", "VA-API": "VA-API",
                    "x264": qsTr("x264 (software)"), "OpenH264": "OpenH264"
                })
                text: !Outbox.videoEncodersProbed ? qsTr("Video encoder: checking…")
                    : Outbox.videoEncoders.length === 0 ? qsTr("Video encoder: none (install ffmpeg); videos are sent as they are")
                    : Outbox.videoEncoders.length === 1 ? qsTr("Video encoder: %1").arg(names[Outbox.videoEncoders[0]] || Outbox.videoEncoders[0])
                    : qsTr("Video encoder: %1, then %2").arg(names[Outbox.videoEncoders[0]] || Outbox.videoEncoders[0])
                          .arg(Outbox.videoEncoders.slice(1).map(e => names[e] || e).join(", "))
                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                font: Kirigami.Theme.smallFont
            }

            // ------------------------------------------------------ startup
            Kirigami.Heading {
                level: 4
                text: qsTr("Startup")
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            Kirigami.Separator { Layout.fillWidth: true }

            QQC2.Switch {
                checked: Settings.autostart
                onToggled: {
                    Settings.autostart = checked;
                    // the truth after the try (a failed write leaves it off)
                    checked = Qt.binding(() => Settings.autostart);
                }
                text: qsTr("Start with the desktop, in the tray")
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: Settings.autostartError !== ""
                text: Settings.autostartError
                color: Kirigami.Theme.negativeTextColor
                font: Kirigami.Theme.smallFont
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Notifications and the unread count work from the start; the window opens from the tray icon.")
                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                font: Kirigami.Theme.smallFont
            }

            // ------------------------------------------------------- typing
            Kirigami.Heading {
                level: 4
                text: qsTr("Typing")
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            Kirigami.Separator { Layout.fillWidth: true }

            QQC2.Switch {
                checked: Settings.spellcheck
                onToggled: Settings.spellcheck = checked
                text: qsTr("Spell checking")
            }
            QQC2.Switch {
                enabled: Settings.spellcheck
                checked: Settings.spellAutoLanguage
                onToggled: Settings.spellAutoLanguage = checked
                text: qsTr("Detect the language of each sentence")
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("To guess the language, the dictionaries of all installed languages are loaded and stay in memory (with many installed, hundreds of MB). Off: the default language only.")
                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                font: Kirigami.Theme.smallFont
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Suggestions and the language are in the right-click menu of the message field. Set the default language in System Settings → Spell Check. Dictionaries come from hunspell packages (e.g. hunspell-en_gb).")
                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                font: Kirigami.Theme.smallFont
            }
            QQC2.Switch {
                checked: Settings.emojiHints
                onToggled: Settings.emojiHints = checked
                text: qsTr("Suggest emoji while typing")
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Emoji matching the word you type (e.g. “love”, “cat”) show above the message field. Type a colon to look one up: “:heart”, “:joy”. Tab inserts the first.")
                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                font: Kirigami.Theme.smallFont
            }

            // ------------------------------------------------------- accounts
            Kirigami.Heading {
                level: 4
                text: qsTr("Telegram")
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            Kirigami.Separator { Layout.fillWidth: true }
            RowLayout {
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: Telegram.ready ? qsTr("Logged in. Chats, files and the login stay in ~/.local/share/kmessaging/telegram.")
                                         : qsTr("Not logged in.")
                }
                QQC2.Button {
                    visible: Telegram.ready
                    text: qsTr("Log out")
                    icon.name: "system-log-out"
                    onClicked: logoutConfirm.open()
                }
            }
            Kirigami.PromptDialog {
                id: logoutConfirm
                title: qsTr("Log out of Telegram?")
                subtitle: qsTr("This computer stops receiving your Telegram messages; its chats and files are deleted here.")
                standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
                onAccepted: Telegram.logOut()
            }
        }
    }
}
