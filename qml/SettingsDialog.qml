import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import WhatevrKde

// Ustawienia: wallpaper, text size, UI scale, bubble colours, typing aids.
// Everything applies at once and is saved by Settings (C++).
Kirigami.Dialog {
    id: dialog

    title: qsTr("Ustawienia")
    preferredWidth: Kirigami.Units.gridUnit * 34
    preferredHeight: Math.min(root.height - Kirigami.Units.gridUnit * 4, Kirigami.Units.gridUnit * 40)
    standardButtons: Kirigami.Dialog.Close
    padding: Kirigami.Units.largeSpacing

    FileDialog {
        id: wallpaperDialog
        title: qsTr("Wybierz obraz tła")
        nameFilters: [qsTr("Obrazy (*.png *.jpg *.jpeg *.webp *.avif)")]
        onAccepted: Settings.customBackground = Desktop.localPath(selectedFile)
    }

    ColorDialog {
        id: colorDialog
        property bool own: true
        title: own ? qsTr("Kolor moich dymków") : qsTr("Kolor dymków innych")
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
            text: qsTr("Motyw")
            checkable: true
            checked: !row.current.valid
            onClicked: Settings.useThemeBubble(row.own)
            QQC2.ToolTip.text: qsTr("Kolory z bieżącego schematu kolorów Plasmy")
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
            text: qsTr("Inny…")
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
            sourceSize.width: Settings.backgroundTiled ? Settings.tileDecodeWidth : 0
            opacity: Settings.backgroundOpacity
        }
        ColumnLayout {
            id: col
            anchors.fill: parent
            anchors.margins: Kirigami.Units.largeSpacing
            Repeater {
                model: [{mine: false, text: qsTr("Cześć! Jak Ci się podoba nowy wygląd? 🙂")},
                        {mine: true, text: qsTr("Wygląda świetnie, dzięki 👍")}]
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

    QQC2.ScrollView {
        id: scroll
        contentWidth: availableWidth
        QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff

        ColumnLayout {
            id: form
            width: scroll.availableWidth - Kirigami.Units.smallSpacing
            spacing: Kirigami.Units.smallSpacing

            QQC2.Label { text: qsTr("Podgląd:"); Layout.topMargin: Kirigami.Units.smallSpacing }
            Preview {
                Layout.fillWidth: true
            }

            // ---------------------------------------------------- wallpaper
            Kirigami.Heading {
                level: 4
                text: qsTr("Tło czatu")
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            Kirigami.Separator { Layout.fillWidth: true }

            QQC2.Label { text: qsTr("Tło:"); Layout.topMargin: Kirigami.Units.smallSpacing }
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
                                sourceSize.width: 313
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
                            text: qsTr("Własne…")
                            font: Kirigami.Theme.smallFont
                        }
                    }
                }
            }

            // an own picture: a pattern to repeat, or a photo to fill with
            RowLayout {
                visible: Settings.background === "custom"
                Layout.fillWidth: true
                QQC2.Label { text: qsTr("Własny obraz:") }
                QQC2.RadioButton {
                    text: qsTr("Kafelki")
                    checked: Settings.customTiled
                    onToggled: if (checked) Settings.customTiled = true
                }
                QQC2.RadioButton {
                    text: qsTr("Wypełnij (przytnij)")
                    checked: !Settings.customTiled
                    onToggled: if (checked) Settings.customTiled = false
                }
                Item { Layout.fillWidth: true }
                QQC2.Button {
                    text: qsTr("Zmień…")
                    icon.name: "document-open"
                    onClicked: wallpaperDialog.open()
                }
            }

            QQC2.Label { text: qsTr("Intensywność tła:"); Layout.topMargin: Kirigami.Units.smallSpacing }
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
                text: qsTr("Tekst i skala")
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            Kirigami.Separator { Layout.fillWidth: true }

            QQC2.Label { text: qsTr("Rozmiar tekstu w czacie:"); Layout.topMargin: Kirigami.Units.smallSpacing }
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
                    text: qsTr("Przywróć 100%")
                    enabled: Settings.fontScale !== 1
                    onClicked: Settings.fontScale = 1
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                }
            }

            QQC2.Label { text: qsTr("Skala interfejsu:"); Layout.topMargin: Kirigami.Units.smallSpacing }
            RowLayout {
                Layout.fillWidth: true
                QQC2.ToolButton {
                    icon.name: "zoom-out"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Pomniejsz (Ctrl+−)")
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
                    text: qsTr("Powiększ (Ctrl++)")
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
                text: qsTr("W oknie: Ctrl + kółko myszy, Ctrl + plus / minus, Ctrl + 0.")
                color: Kirigami.Theme.disabledTextColor
                font: Kirigami.Theme.smallFont
            }

            // --------------------------------------------------- bubble colours
            Kirigami.Heading {
                level: 4
                text: qsTr("Kolory dymków")
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            Kirigami.Separator { Layout.fillWidth: true }

            QQC2.Label { text: qsTr("Moje wiadomości:"); Layout.topMargin: Kirigami.Units.smallSpacing }
            SwatchRow {
                Layout.fillWidth: true
                own: true
            }
            QQC2.Label { text: qsTr("Wiadomości innych:"); Layout.topMargin: Kirigami.Units.smallSpacing }
            SwatchRow {
                Layout.fillWidth: true
                own: false
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Kolor tekstu, godzin i linków dobiera się sam, żeby był czytelny na wybranym kolorze.")
                color: Kirigami.Theme.disabledTextColor
                font: Kirigami.Theme.smallFont
            }

            RowLayout {
                Layout.topMargin: Kirigami.Units.smallSpacing
                QQC2.Label { text: qsTr("Zdjęcia przy dymkach:") }
                QQC2.ComboBox {
                    model: [qsTr("Bez zdjęć"), qsTr("Rozmówców"), qsTr("Rozmówców i moje")]
                    currentIndex: Settings.bubbleAvatars
                    onActivated: index => Settings.bubbleAvatars = index
                }
            }

            // ------------------------------------------------------- typing
            Kirigami.Heading {
                level: 4
                text: qsTr("Pisanie")
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            Kirigami.Separator { Layout.fillWidth: true }

            QQC2.Switch {
                checked: Settings.spellcheck
                onToggled: Settings.spellcheck = checked
                text: qsTr("Sprawdzanie pisowni")
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Podpowiedzi poprawek i wybór języka są w menu pod prawym przyciskiem myszy w polu wiadomości. Domyślny język ustawisz w Ustawieniach systemowych → Sprawdzanie pisowni. Polski słownik: pakiet hunspell-pl.")
                color: Kirigami.Theme.disabledTextColor
                font: Kirigami.Theme.smallFont
            }
            QQC2.Switch {
                checked: Settings.emojiHints
                onToggled: Settings.emojiHints = checked
                text: qsTr("Podpowiadanie emotek podczas pisania")
            }
            QQC2.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Nad polem wiadomości pojawiają się emotki pasujące do pisanego słowa (np. „kocham”, „kot”). Wpisz dwukropek, żeby wyszukać emotkę: „:serce”, „:joy”. Tab wstawia pierwszą.")
                color: Kirigami.Theme.disabledTextColor
                font: Kirigami.Theme.smallFont
            }
        }
    }
}
