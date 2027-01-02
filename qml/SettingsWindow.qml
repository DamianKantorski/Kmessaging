import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging
import "Helpers.js" as H

// Ustawienia in a window of their own, like a KDE app's settings: the
// categories down the left side, a page each. Everything applies at once and
// is saved by Settings (C++).
QQC2.ApplicationWindow {
    id: dialog

    title: qsTr("Settings")
    width: Kirigami.Units.gridUnit * (Desktop.phone ? 22 : 46)
    height: Kirigami.Units.gridUnit * (Desktop.phone ? 44 : 36)
    minimumWidth: Kirigami.Units.gridUnit * (Desktop.phone ? 15 : 30)
    minimumHeight: Kirigami.Units.gridUnit * 22
    // (Android gives a dialog the size it asks for, a window the whole screen)
    flags: Qt.platform.os === "android" ? Qt.Window : Qt.Dialog
    color: Kirigami.Theme.backgroundColor
    // the category shown
    property int page: 0
    // a phone: the categories are a list over the whole window, and the one
    // tapped opens in its place
    property bool pageOpen: false
    // a picture or a sound just chosen could not be read
    property bool badAvatar: false
    property bool badSound: false
    function back() {
        if (Desktop.phone && pageOpen)
            pageOpen = false;
        else if (moves)
            depart.restart();
        else
            close();
    }

    readonly property var networks: [{id: "whatsapp", name: "WhatsApp"}, {id: "telegram", name: "Telegram"},
                                     {id: "messenger", name: "Messenger"}, {id: "instagram", name: "Instagram"},
                                     {id: "signal", name: "Signal"},
                                     {id: "session", name: "Session"}]
    // whose chat background is being set: a network's, or "" for all
    property string wallFor: ""
    readonly property var wall: Settings.backgroundFor(wallFor, Settings.serviceBackgrounds)
    function setWall(key, value) { Settings.setBackgroundFor(wallFor, key, value); }

    // ---- on a phone nothing comes or goes at once
    readonly property bool moves: Desktop.phone && Motion.on
    // the window's content: 0 not there .. 1
    property real there: 1
    // a page just opened (or the list of them, gone back to) on its way in
    property real turned: 1
    property int turnedFrom: 1
    onPageOpenChanged: {
        if (!moves || !visible)
            return;
        turnedFrom = pageOpen ? 1 : -1;
        turned = 0;
        turning.frames = 0;
        turning.start();
    }
    // (once it is made and has been drawn: the long frames are not of the move)
    FrameAnimation {
        id: turning
        property int frames: 0
        onTriggered: {
            if (++frames < 3)
                return;
            stop();
            turn.restart();
        }
    }
    FrameAnimation {
        id: arriving
        property int frames: 0
        onTriggered: {
            if (++frames < 3)
                return;
            stop();
            arrive.restart();
        }
    }
    // the page in front comes in again
    function showSpeed() {
        if (!Motion.on)
            return;
        turnedFrom = 1;
        turned = 0;
        turning.frames = 0;
        turning.start();
    }
    NumberAnimation { id: turn; target: dialog; property: "turned"; from: 0; to: 1; duration: Motion.ms(240); easing.type: Easing.OutCubic }
    NumberAnimation { id: arrive; target: dialog; property: "there"; to: 1; duration: Motion.ms(210); easing.type: Easing.OutCubic }
    NumberAnimation { id: depart; target: dialog; property: "there"; to: 0; duration: Motion.ms(90); onFinished: { dialog.close(); dialog.there = 1; } }

    // another skin: the old look fades off the new one, here and in the main
    // window where both are seen
    function wear(id) {
        if (Skins.active === id)
            return;
        let covers = [], waiting = 0;
        const put = () => {
            if (--waiting > 0)
                return;
            Skins.active = id;
            for (const c of covers)
                c.uncover();
        };
        if (Motion.on) {
            // (counted before the first picture can be there)
            const both = Desktop.phone ? [oldLook] : [oldLook, root.oldLook];
            waiting = both.length + 1;
            for (const c of both) {
                if (c.cover(put))
                    covers.push(c);
                else
                    --waiting;
            }
        } else {
            waiting = 1;
        }
        put();
    }
    LookFade { id: oldLook; over: dialog }

    function open() {
        if (moves && !visible) {
            depart.stop();
            there = 0;
            arriving.frames = 0;
            arriving.start();
        }
        show();
        raise();
        requestActivate();
    }
    // the last category
    function openAbout() {
        page = categories.length - 1;
        pageOpen = true;
        open();
    }

    Shortcut {
        sequences: [StandardKey.Cancel, StandardKey.Close, "Back"] // (a phone's)
        // (a window opened from here has the same keys, and this one's count
        // in it too: asked by two, Qt would tell neither)
        enabled: !(skinEditor.item && skinEditor.item.visible) && !(reportLoader.item && reportLoader.item.visible)
        onActivated: dialog.back()
    }

    FileDialog {
        id: wallpaperDialog
        title: qsTr("Choose a background picture")
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.webp *.avif)")]
        onAccepted: dialog.setWall("customBackground", Desktop.localPath(selectedFile))
    }

    FileDialog {
        id: selfAvatarDialog
        title: qsTr("Choose my picture")
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.webp *.avif)")]
        onAccepted: dialog.badAvatar = !Settings.setSelfAvatarFrom(Desktop.localPath(selectedFile))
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

    FileDialog {
        id: skinDialog
        title: qsTr("Install a skin")
        nameFilters: [qsTr("Skins and colour schemes (*.kmskin *.colors *.zip)")]
        onAccepted: {
            const id = Skins.install(Desktop.localPath(selectedFile));
            if (id !== "")
                dialog.wear(id);
        }
    }

    FileDialog {
        id: skinExportDialog
        property string skinName
        title: qsTr("Save my look as a skin")
        fileMode: FileDialog.SaveFile
        currentFolder: Desktop.saveFolder()
        defaultSuffix: "kmskin"
        nameFilters: [qsTr("Kmessaging skins (*.kmskin)")]
        onAccepted: Skins.exportCurrent(Desktop.localPath(selectedFile), skinName)
    }

    FileDialog {
        id: soundDialog
        title: qsTr("Choose a sound")
        nameFilters: [qsTr("Sounds (*.wav *.ogg *.oga *.opus *.mp3 *.flac *.m4a)")]
        onAccepted: {
            const id = Sounds.addFile(Desktop.localPath(selectedFile));
            dialog.badSound = id === "";
            if (id !== "") {
                Sounds.sound = id;
                Sounds.preview(id);
            }
        }
    }

    Loader {
        id: reportLoader
        active: false
        visible: false
        sourceComponent: BugReportWindow { }
    }

    // the skin editor, a window of its own beside this one
    Loader {
        id: skinEditor
        active: false
        sourceComponent: SkinEditor {
            onClosing: Qt.callLater(() => skinEditor.active = false)
        }
    }
    // base: the skin to begin with ("": the system's colours); name: of the
    // one being changed, "" for a new one
    function editSkin(base, name) {
        if (skinEditor.item) {
            skinEditor.item.raise();
            skinEditor.item.requestActivate();
            return;
        }
        skinEditor.active = true;
        skinEditor.item.edit(base, name);
    }

    // the sounds to choose from; `service` for one network's (with "the same
    // as above" first), "" for the general one
    component SoundBox: QQC2.ComboBox {
        id: box
        property string service: ""
        readonly property string chosen: service === "" ? Sounds.sound : (Sounds.perService[service] ?? "")
        model: (service === "" ? [] : [{id: "", name: qsTr("As above")}]).concat(Sounds.choices)
        textRole: "name"
        valueRole: "id"
        // (indexOfValue has nothing to look in before the model is there)
        currentIndex: Math.max(0, model.findIndex(c => c.id === chosen))
        onActivated: index => {
            const id = model[index].id;
            if (service === "")
                Sounds.sound = id;
            else
                Sounds.setServiceSound(service, id);
            if (id !== "")
                Sounds.preview(id);
            currentIndex = Qt.binding(() => Math.max(0, box.model.findIndex(c => c.id === box.chosen)));
        }
    }

    // a skin to pick: a small window in its colours with two bubbles
    component SkinCard: QQC2.AbstractButton {
        id: card
        property var skin
        readonly property bool system: skin.id === ""
        padding: Kirigami.Units.smallSpacing
        bottomPadding: 0
        // (two beside each other on a phone)
        width: Desktop.phone && parent ? Math.floor((parent.width - Kirigami.Units.smallSpacing) / 2) : Kirigami.Units.gridUnit * 9
        height: Kirigami.Units.gridUnit * 7.5
        checkable: true
        checked: Skins.active === skin.id
        // (a click must not break the binding: the C++ side decides)
        onClicked: {
            dialog.wear(skin.id);
            checked = Qt.binding(() => Skins.active === card.skin.id);
        }
        Accessible.name: skin.name
        QQC2.ToolTip.visible: hovered && QQC2.ToolTip.text !== ""
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
        QQC2.ToolTip.text: system ? "" : [skin.description, skin.author !== "" ? qsTr("By %1").arg(skin.author) : "", skin.version]
                                         .filter(s => s !== "").join("\n")
        background: Rectangle {
            radius: Kirigami.Units.cornerRadius
            color: card.skin.window
            border.width: card.checked ? 3 : 1
            border.color: card.checked ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.2)
        }
        contentItem: Item {
            Rectangle {
                id: chat
                anchors.fill: parent
                anchors.bottomMargin: caption.height
                color: "transparent"
                Rectangle {
                    x: Kirigami.Units.smallSpacing
                    y: Kirigami.Units.smallSpacing * 1.5
                    width: parent.width * 0.55
                    height: Kirigami.Units.gridUnit * 1.2
                    radius: height / 2
                    color: card.skin.other
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        x: parent.radius
                        width: parent.width - 2 * x
                        height: 3
                        radius: 1.5
                        color: Settings.dimTextOn(card.skin.other)
                    }
                }
                Rectangle {
                    x: parent.width - width - Kirigami.Units.smallSpacing
                    y: Kirigami.Units.smallSpacing * 2.5 + Kirigami.Units.gridUnit * 1.2
                    width: parent.width * 0.6
                    height: Kirigami.Units.gridUnit * 1.2
                    radius: height / 2
                    color: card.skin.own
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        x: parent.radius
                        width: parent.width - 2 * x
                        height: 3
                        radius: 1.5
                        color: Settings.dimTextOn(card.skin.own)
                    }
                }
                // the message field and its button
                Rectangle {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: Kirigami.Units.smallSpacing }
                    height: Kirigami.Units.gridUnit
                    radius: height / 2
                    color: card.skin.view
                    border.width: 1
                    border.color: Qt.alpha(card.skin.text, 0.15)
                    Rectangle {
                        anchors { right: parent.right; top: parent.top; bottom: parent.bottom; margins: 3 }
                        width: height * 2
                        radius: height / 2
                        color: card.skin.accent
                    }
                }
            }
            QQC2.Label {
                id: caption
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                topPadding: Kirigami.Units.smallSpacing
                bottomPadding: Kirigami.Units.smallSpacing
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: card.skin.name
                color: Settings.textOn(card.skin.window)
            }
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
            QQC2.ToolTip.text: qsTr("Colours from the skin or the system's colour scheme")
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
            visible: dialog.wall.source.toString() !== ""
            source: dialog.wall.source
            fillMode: dialog.wall.tiled ? Image.Tile : Image.PreserveAspectCrop
            sourceSize.width: dialog.wall.tiled
                ? (dialog.wall.tileLogicalWidth > 0 ? dialog.wall.tileLogicalWidth : dialog.wall.tileDecodeWidth) : 0
            opacity: dialog.wall.backgroundOpacity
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
                        : (Settings.otherBubble.valid ? Settings.otherBubble : H.bubbleOn(Kirigami.Theme.backgroundColor, Kirigami.Theme.alternateBackgroundColor, Kirigami.Theme.textColor))
                    Layout.alignment: modelData.mine ? Qt.AlignRight : Qt.AlignLeft
                    radius: Math.min(height / 2, Math.round(Settings.chatPixelSize * Settings.bubbleRounding))
                    color: bg
                    // the look and the tilt chosen below, as the chat draws them
                    gradient: Settings.bubbleStyle === 1 ? shading : null
                    property Gradient shading: Gradient {
                        GradientStop { position: 0; color: Qt.tint(bg, Qt.rgba(1, 1, 1, 0.3)) }
                        GradientStop { position: 0.12; color: Qt.tint(bg, Qt.rgba(1, 1, 1, 0.14)) }
                        GradientStop { position: 0.5; color: bg }
                        GradientStop { position: 1; color: Qt.tint(bg, Qt.rgba(0, 0, 0, 0.2)) }
                    }
                    rotation: Settings.tiltFor(modelData.text, implicitWidth, implicitHeight)
                    Layout.topMargin: Settings.tiltRoom(rotation, implicitWidth, implicitHeight)
                    Layout.bottomMargin: Layout.topMargin
                    antialiasing: true
                    border.width: 1
                    border.color: Qt.alpha(Kirigami.Theme.textColor, 0.08)
                    Layout.maximumWidth: preview.width * 0.85
                    implicitWidth: Math.ceil(lbl.implicitWidth) + Kirigami.Units.largeSpacing * 2
                    implicitHeight: lbl.implicitHeight + Kirigami.Units.smallSpacing * 3
                    QQC2.Label {
                        id: lbl
                        anchors.centerIn: parent
                        width: parent.width - Kirigami.Units.largeSpacing * 2
                        wrapMode: Text.Wrap
                        text: modelData.text
                        font.pixelSize: Settings.chatPixelSize
                        color: parent.custom ? Settings.textOn(parent.bg) : Kirigami.Theme.textColor
                    }
                }
            }
        }
    }

    // a category's page: it scrolls by itself, its column as wide as the view
    // (on a phone their texts are wrapped, not wider than the screen)
    component LongSwitch: QQC2.Switch {
        Layout.fillWidth: Desktop.phone
        Layout.minimumWidth: Desktop.phone ? 0 : -1
        Component.onCompleted: if (Desktop.phone && contentItem.wrapMode !== undefined) contentItem.wrapMode = Text.Wrap
    }
    component LongCheckBox: QQC2.CheckBox {
        Layout.fillWidth: Desktop.phone
        Layout.minimumWidth: Desktop.phone ? 0 : -1
        Component.onCompleted: if (Desktop.phone && contentItem.wrapMode !== undefined) contentItem.wrapMode = Text.Wrap
    }
    // a name and what is chosen for it: beside each other, on a phone one
    // above the other, as wide as the screen
    component FitRow: GridLayout {
        columns: Desktop.phone ? 1 : 99
        Layout.fillWidth: Desktop.phone
        rowSpacing: Kirigami.Units.smallSpacing
    }
    component Filler: Item {
        visible: !Desktop.phone
        Layout.fillWidth: true
    }
    // On a phone the settings look as the system's own (Samsung's): what belongs
    // together lies on a card, its title small above it
    readonly property real cardMargin: Math.round(Kirigami.Units.gridUnit * 0.55)
    readonly property real cardPadding: Math.round(Kirigami.Units.gridUnit * 0.9)
    readonly property real cardRadius: Math.round(Kirigami.Units.gridUnit * 1.3)
    readonly property real sectionGap: Desktop.phone ? Kirigami.Units.gridUnit * 2 : Kirigami.Units.largeSpacing
    readonly property color cardColor: Kirigami.Theme.backgroundColor.hslLightness < 0.5
                                       ? Qt.tint(Kirigami.Theme.backgroundColor, Qt.rgba(1, 1, 1, 0.07))
                                       : Qt.tint(Kirigami.Theme.backgroundColor, Qt.rgba(1, 1, 1, 0.8))

    component SettingsPage: QQC2.ScrollView {
        id: sp
        readonly property real margin: Desktop.phone ? dialog.cardMargin + dialog.cardPadding : Kirigami.Units.largeSpacing * 1.5
        default property alias items: col.data
        // (as large as the window lets it: its own wish is asked for by no one)
        implicitWidth: 0
        implicitHeight: 0
        contentWidth: availableWidth
        contentHeight: col.implicitHeight + margin * 2

        // the cards: from under each title to the last row before the next
        Item {
            id: cards
            property var places: []
            Component.onCompleted: if (Desktop.phone) Qt.callLater(lay)
            function lay() {
                const out = [];
                let card = null;
                const walk = (from, dy) => {
                    for (const c of from.children) {
                        if (!c.visible || c.height <= 0)
                            continue;
                        if (c.item && c.item.sectionHost === true) {
                            // (a page's part from a file of its own)
                            walk(c.item, dy + c.y);
                        } else if (c.sectionPart === true) {
                            card = null;
                        } else if (!card) {
                            card = {top: dy + c.y, bottom: dy + c.y + c.height};
                            out.push(card);
                        } else {
                            card.bottom = Math.max(card.bottom, dy + c.y + c.height);
                        }
                    }
                };
                walk(col, 0);
                if (JSON.stringify(out) !== JSON.stringify(places))
                    places = out;
            }
            Connections {
                target: Desktop.phone ? col : null
                function onImplicitHeightChanged() { Qt.callLater(cards.lay) }
                function onHeightChanged() { Qt.callLater(cards.lay) }
                function onWidthChanged() { Qt.callLater(cards.lay) }
                // (nothing in a page is visible before it is)
                function onVisibleChanged() { Qt.callLater(cards.lay) }
            }
            Repeater {
                model: cards.places
                delegate: Rectangle {
                    required property var modelData
                    x: dialog.cardMargin
                    y: sp.margin + modelData.top - dialog.cardPadding
                    width: sp.availableWidth - dialog.cardMargin * 2
                    height: modelData.bottom - modelData.top + dialog.cardPadding * 2
                    radius: dialog.cardRadius
                    color: dialog.cardColor
                }
            }
        }
        ColumnLayout {
            id: col
            x: sp.margin
            y: sp.margin
            width: sp.availableWidth - sp.margin * 2
            spacing: Kirigami.Units.smallSpacing
            // one row that can't be narrower makes the whole column wider
            // than a phone's screen, and every text in it is cut
            function keepIn() {
                if (!Desktop.phone)
                    return;
                for (const c of children)
                    if (c.Layout.maximumWidth === Number.POSITIVE_INFINITY)
                        c.Layout.maximumWidth = Qt.binding(() => Math.max(0, col.width));
            }
            onChildrenChanged: keepIn()
            Component.onCompleted: keepIn()
        }
    }

    component CategoryRow: QQC2.AbstractButton {
        id: row
        required property int at
        property bool first: false
        property bool last: false
        width: parent ? parent.width : 0
        height: Math.max(Math.round(Kirigami.Units.gridUnit * 3), label.implicitHeight + Kirigami.Units.largeSpacing * 2)
        focusPolicy: Qt.TabFocus
        text: dialog.categories[at].name
        onClicked: {
            dialog.page = at;
            dialog.pageOpen = true;
        }
        background: Rectangle {
            color: Qt.alpha(Kirigami.Theme.textColor, row.down || row.visualFocus ? 0.1 : 0)
            topLeftRadius: row.first ? dialog.cardRadius : 0
            topRightRadius: topLeftRadius
            bottomLeftRadius: row.last ? dialog.cardRadius : 0
            bottomRightRadius: bottomLeftRadius
            Behavior on color { ColorAnimation { duration: Motion.ms(100) } }
        }
        contentItem: Item {
            Kirigami.Icon {
                id: mark
                x: Math.round(Kirigami.Units.gridUnit * 1)
                anchors.verticalCenter: parent.verticalCenter
                width: Math.round(Kirigami.Units.gridUnit * 1.5)
                height: width
                source: dialog.categories[row.at].icon
            }
            QQC2.Label {
                id: label
                anchors { left: mark.right; leftMargin: mark.x; right: parent.right; rightMargin: mark.x; verticalCenter: parent.verticalCenter }
                text: row.text
                elide: Text.ElideRight
            }
            Rectangle {
                visible: !row.last
                anchors { left: label.left; right: label.right; bottom: parent.bottom }
                height: 1
                color: Qt.alpha(Kirigami.Theme.textColor, 0.15)
            }
        }
    }

    // one page after another in a window (the list of them is at the side)
    PageTurn {
        id: pageTurn
        parent: dialog.contentItem
        // (over the pages, where they are now; in their layout it would be one
        // more row of it)
        function turnPage(to) {
            const at = pages.mapToItem(parent, 0, 0);
            x = at.x;
            y = at.y;
            width = pages.width;
            height = pages.height;
            play(pages, to, to - pages.currentIndex);
        }
        z: 1
        down: Kirigami.Units.gridUnit * 2
    }

    // made when first looked at, all of them together take a second on a phone
    component PageLoader: Loader {
        required property int at
        property bool seen: false
        readonly property bool looked: dialog.visible && dialog.page === at && (!Desktop.phone || dialog.pageOpen)
        onLookedChanged: if (looked) seen = true
        Component.onCompleted: if (looked) seen = true
        active: seen
    }

    readonly property var categories: [
        {name: qsTr("Appearance"), icon: "preferences-desktop-theme-global"},
        {name: qsTr("Skins"), icon: "preferences-desktop-color"},
        {name: qsTr("Messages"), icon: "mail-message"},
        {name: qsTr("Sound"), icon: "preferences-desktop-sound"},
        {name: qsTr("Typing"), icon: "tools-check-spelling"},
        {name: qsTr("Autostart"), icon: "system-run"},
        {name: qsTr("Accounts"), icon: "preferences-system-users"},
        {name: qsTr("Storage"), icon: "drive-harddisk"},
        {name: qsTr("Updates"), icon: "update-none"},
        {name: qsTr("About"), icon: "help-about"}
    ]

    FontMetrics { id: categoryFont; font: categoryProbe.font }
    QQC2.ItemDelegate {
        id: categoryProbe
        visible: false
        display: QQC2.AbstractButton.TextUnderIcon
        icon.name: "system-run"
        icon.width: Kirigami.Units.iconSizes.medium
        icon.height: Kirigami.Units.iconSizes.medium
        text: dialog.categories.reduce((a, c) =>
            categoryFont.advanceWidth(c.name) > categoryFont.advanceWidth(a) ? c.name : a, "")
    }

    footer: KeyboardSpace {}
    header: PhoneBar {
        title: dialog.pageOpen ? dialog.categories[dialog.page].name : dialog.title
        onBack: dialog.back()
        opacity: dialog.there
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        opacity: dialog.there * dialog.turned
        layer.enabled: Desktop.phone && opacity > 0 && opacity < 1
        transform: Translate {
            x: (1 - dialog.turned) * dialog.turnedFrom * Kirigami.Units.gridUnit * 3
            y: (1 - dialog.there) * Kirigami.Units.gridUnit * 1.5
        }

        // on a phone as in its own settings: a row each, in groups on cards
        Flickable {
            visible: Desktop.phone && !dialog.pageOpen
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentHeight: groups.height + groups.y * 2
            Column {
                id: groups
                x: dialog.cardMargin
                y: dialog.cardMargin
                width: parent.width - x * 2
                spacing: Math.round(Kirigami.Units.gridUnit * 1.1)
                Repeater {
                    // (Android starts no app with a session)
                    model: Desktop.phone ? [[0, 1], [2, 3], Qt.platform.os === "android" ? [6, 7] : [5, 6, 7], [8, 9]] : []
                    delegate: Rectangle {
                        id: group
                        required property var modelData
                        width: groups.width
                        height: groupRows.height
                        radius: dialog.cardRadius
                        color: dialog.cardColor
                        Column {
                            id: groupRows
                            width: parent.width
                            Repeater {
                                model: group.modelData
                                delegate: CategoryRow {
                                    required property int modelData
                                    required property int index
                                    at: modelData
                                    first: index === 0
                                    last: index === group.modelData.length - 1
                                }
                            }
                        }
                    }
                }
            }
        }

        // the categories, as in qBittorrent's or Dolphin's settings
        QQC2.ScrollView {
            visible: !Desktop.phone
            Layout.fillHeight: true
            // as wide as the longest name or the icon, whichever is wider,
            // measured on a delegate like the real ones
            Layout.preferredWidth: categoryProbe.implicitWidth + Kirigami.Units.smallSpacing * 2
                                   + (QQC2.ScrollBar.vertical.visible ? QQC2.ScrollBar.vertical.width : 0)
            QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff
            ListView {
                id: categoryList
                model: dialog.categories
                currentIndex: dialog.page
                topMargin: Kirigami.Units.smallSpacing
                bottomMargin: Kirigami.Units.smallSpacing
                spacing: Kirigami.Units.smallSpacing
                keyNavigationEnabled: true
                onCurrentIndexChanged: dialog.page = currentIndex
                delegate: QQC2.ItemDelegate {
                    required property var modelData
                    required property int index
                    width: ListView.view.width - Kirigami.Units.smallSpacing * 2
                    x: Kirigami.Units.smallSpacing
                    highlighted: index === dialog.page
                    display: QQC2.AbstractButton.TextUnderIcon
                    icon.name: modelData.icon
                    icon.width: Kirigami.Units.iconSizes.medium
                    icon.height: Kirigami.Units.iconSizes.medium
                    text: modelData.name
                    onClicked: dialog.page = index
                }
            }
        }
        Kirigami.Separator {
            visible: !Desktop.phone
            Layout.fillHeight: true
        }

        ColumnLayout {
            visible: !Desktop.phone || dialog.pageOpen
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            StackLayout {
                id: pages
                Layout.fillWidth: true
                Layout.fillHeight: true
                readonly property int wanted: dialog.page
                onWantedChanged: {
                    if (!Desktop.phone && dialog.visible)
                        pageTurn.turnPage(wanted);
                    else
                        currentIndex = wanted;
                }
                Component.onCompleted: currentIndex = wanted

                PageLoader {
                at: 0
                sourceComponent: SettingsPage {
                QQC2.Label { text: qsTr("Preview:"); Layout.topMargin: Kirigami.Units.smallSpacing }
                Preview {
                    Layout.fillWidth: true
                }

                // ---------------------------------------------------- wallpaper
                SectionTitle {
                    text: qsTr("Chat background")
                    follows: true
                }
                SectionLine {}

                FitRow {
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    QQC2.Label { text: qsTr("Background for:") }
                    NetworkIcon {
                        visible: dialog.wallFor !== ""
                        service: dialog.wallFor
                    }
                    QQC2.ComboBox {
                        id: wallBox
                        Layout.fillWidth: Desktop.phone
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 14
                        textRole: "name"
                        valueRole: "id"
                        // those with a background of their own are marked
                        model: [{id: "", name: qsTr("All networks")}].concat(dialog.networks.map(n =>
                            ({id: n.id, name: Settings.serviceBackgrounds[n.id] ? qsTr("%1 (its own)").arg(n.name) : n.name})))
                        currentIndex: Math.max(0, model.findIndex(n => n.id === dialog.wallFor))
                        delegate: QQC2.ItemDelegate {
                            required property var modelData
                            required property int index
                            width: ListView.view ? ListView.view.width : implicitWidth
                            highlighted: wallBox.highlightedIndex === index
                            icon.source: modelData.id !== "" ? "qrc:/networks/" + modelData.id + ".svg" : ""
                            icon.color: "transparent"
                            text: modelData.name
                        }
                        onActivated: index => {
                            dialog.wallFor = model[index].id;
                            currentIndex = Qt.binding(() => Math.max(0, wallBox.model.findIndex(n => n.id === dialog.wallFor)));
                        }
                    }
                    QQC2.Button {
                        visible: dialog.wallFor !== "" && dialog.wall.own
                        text: qsTr("As in all networks")
                        icon.name: "edit-undo"
                        onClicked: Settings.clearBackgroundFor(dialog.wallFor)
                    }
                    Filler {}
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: dialog.wallFor !== "" && !dialog.wall.own
                    wrapMode: Text.Wrap
                    text: qsTr("This network has the common background. Pick one here to give it its own.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }
                QQC2.Label {
                    readonly property var own: dialog.networks.filter(n => Settings.serviceBackgrounds[n.id])
                    Layout.fillWidth: true
                    visible: dialog.wallFor === "" && own.length > 0
                    wrapMode: Text.Wrap
                    text: qsTr("With a background of their own: %1. One picked here replaces them.").arg(own.map(n => n.name).join(", "))
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }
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
                            checked: dialog.wall.background === modelData.id
                            // (a click must not break the binding)
                            onClicked: {
                                dialog.setWall("background", modelData.id);
                                checked = Qt.binding(() => dialog.wall.background === modelData.id);
                            }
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
                        checked: dialog.wall.background === "custom"
                        onClicked: {
                            checked = Qt.binding(() => dialog.wall.background === "custom");
                            wallpaperDialog.open();
                        }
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
                                visible: dialog.wall.customBackground !== ""
                                source: dialog.wall.customBackground ? Desktop.fileUrl(dialog.wall.customBackground) : ""
                                fillMode: Image.PreserveAspectCrop
                                sourceSize.width: 200
                            }
                        }
                        contentItem: Item {
                            Kirigami.Icon {
                                anchors.centerIn: parent
                                anchors.verticalCenterOffset: -Kirigami.Units.gridUnit * 0.5
                                visible: dialog.wall.customBackground === ""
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
                FitRow {
                    visible: dialog.wall.background === "custom"
                    Layout.fillWidth: true
                    QQC2.Label { text: qsTr("Own picture:") }
                    QQC2.RadioButton {
                        text: qsTr("Tiles")
                        checked: dialog.wall.customTiled
                        onToggled: if (checked) dialog.setWall("customTiled", true)
                    }
                    QQC2.RadioButton {
                        text: qsTr("Fill (crop)")
                        checked: !dialog.wall.customTiled
                        onToggled: if (checked) dialog.setWall("customTiled", false)
                    }
                    Filler {}
                    QQC2.Button {
                        text: qsTr("Change…")
                        icon.name: "document-open"
                        onClicked: wallpaperDialog.open()
                    }
                }

                QQC2.Label { text: qsTr("Background intensity:"); Layout.topMargin: Kirigami.Units.smallSpacing }
                RowLayout {
                    Layout.fillWidth: true
                    enabled: dialog.wall.background !== "none"
                    QQC2.Slider {
                        Layout.fillWidth: true
                        from: 0.1
                        to: 1
                        stepSize: 0.05
                        value: dialog.wall.backgroundOpacity
                        onMoved: dialog.setWall("backgroundOpacity", value)
                    }
                    QQC2.Label {
                        text: Math.round(dialog.wall.backgroundOpacity * 100) + "%"
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 2.5
                    }
                }

                // ------------------------------------------------- text and scale
                SectionTitle {
                    text: qsTr("Text and scale")
                    follows: true
                }
                SectionLine {}

                FitRow {
                    visible: Settings.ownEmojiAvailable
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    QQC2.Label { text: qsTr("Emoji:") }
                    QQC2.RadioButton {
                        text: qsTr("Fluent (built in)")
                        checked: Settings.ownEmoji
                        onToggled: if (checked) Settings.ownEmoji = true
                    }
                    QQC2.RadioButton {
                        text: qsTr("The system's")
                        checked: !Settings.ownEmoji
                        onToggled: if (checked) Settings.ownEmoji = false
                    }
                    QQC2.Label { visible: !Desktop.phone; text: "😀 😎 🫶 👍 🎉"; font.pixelSize: Settings.chatPixelSize * 1.4 }
                }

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

                QQC2.Label { text: qsTr("Chat list text size:"); Layout.topMargin: Kirigami.Units.smallSpacing }
                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Slider {
                        Layout.fillWidth: true
                        from: 0.7
                        to: 2.0
                        stepSize: 0.05
                        value: Settings.listFontScale
                        onMoved: Settings.listFontScale = value
                    }
                    QQC2.Label {
                        text: Math.round(Settings.listFontScale * 100) + "%"
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 2.5
                    }
                    QQC2.ToolButton {
                        icon.name: "edit-undo"
                        display: QQC2.AbstractButton.IconOnly
                        text: qsTr("Reset to 100%")
                        enabled: Settings.listFontScale !== 1
                        onClicked: Settings.listFontScale = 1
                        QQC2.ToolTip.text: text
                        QQC2.ToolTip.visible: hovered
                    }
                }

                QQC2.Label { text: qsTr("Icons above the chat list:"); Layout.topMargin: Kirigami.Units.smallSpacing }
                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Slider {
                        Layout.fillWidth: true
                        from: 0.7
                        to: 2.0
                        stepSize: 0.05
                        value: Settings.headerIconScale
                        onMoved: Settings.headerIconScale = value
                    }
                    QQC2.Label {
                        text: Math.round(Settings.headerIconScale * 100) + "%"
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 2.5
                    }
                    QQC2.ToolButton {
                        icon.name: "edit-undo"
                        display: QQC2.AbstractButton.IconOnly
                        text: qsTr("Reset to 100%")
                        enabled: Settings.headerIconScale !== 1
                        onClicked: Settings.headerIconScale = 1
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
                    visible: !Desktop.phone
                    wrapMode: Text.Wrap
                    text: qsTr("In the window: Ctrl + mouse wheel, Ctrl + plus / minus, Ctrl + 0.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }

                // ------------------------------------------------------ animations
                SectionTitle {
                    text: qsTr("Animations")
                    follows: true
                }
                SectionLine {}
                LongSwitch {
                    Layout.fillWidth: true
                    text: qsTr("Animate the interface")
                    checked: Settings.animations
                    onToggled: Settings.animations = checked
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: Settings.animations && !Motion.on
                    wrapMode: Text.Wrap
                    text: qsTr("Animations are off in the system")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }
                QQC2.Label { text: qsTr("Animation speed:"); enabled: Motion.on; Layout.topMargin: Kirigami.Units.smallSpacing }
                RowLayout {
                    Layout.fillWidth: true
                    enabled: Motion.on
                    QQC2.Slider {
                        Layout.fillWidth: true
                        // 25% .. 400%, with 100% in the middle: each step
                        // is as much faster than the one before
                        from: -1
                        to: 1
                        stepSize: 0.1
                        value: Math.log(Settings.animationSpeed) / Math.log(4)
                        onMoved: Settings.animationSpeed = Math.pow(4, value)
                        // (this page comes in again, to see it on)
                        onPressedChanged: if (!pressed) dialog.showSpeed()
                    }
                    QQC2.Label {
                        text: Math.round(Settings.animationSpeed * 100) + "%"
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 2.5
                    }
                    QQC2.ToolButton {
                        icon.name: "edit-undo"
                        display: QQC2.AbstractButton.IconOnly
                        text: qsTr("Reset to 100%")
                        enabled: Settings.animationSpeed !== 1
                        onClicked: { Settings.animationSpeed = 1; dialog.showSpeed(); }
                        QQC2.ToolTip.text: text
                        QQC2.ToolTip.visible: hovered
                    }
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Networks, chats, settings and skins, the same on every screen. The bubble that falls apart has a speed of its own in Messages.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }

                // --------------------------------------------------- bubble colours
                SectionTitle {
                    text: qsTr("Bubble colours")
                    follows: true
                }
                SectionLine {}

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

                FitRow {
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    QQC2.Label { text: qsTr("Pictures beside bubbles:") }
                    QQC2.ComboBox {
                        Layout.fillWidth: Desktop.phone
                        model: [qsTr("None"), qsTr("Others'"), qsTr("Others' and mine")]
                        currentIndex: Settings.bubbleAvatars
                        onActivated: index => Settings.bubbleAvatars = index
                    }
                }
                GridLayout {
                    columns: Desktop.phone ? 2 : 9
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    columnSpacing: Kirigami.Units.largeSpacing
                    // only drawn with "Others' and mine" above
                    enabled: Settings.bubbleAvatars === 2
                    QQC2.Label { text: qsTr("My picture:") }
                    Avatar {
                        implicitWidth: Kirigami.Units.iconSizes.medium
                        path: Settings.selfAvatar
                        name: qsTr("You")
                    }
                    QQC2.Button {
                        Layout.columnSpan: Desktop.phone ? 2 : 1
                        icon.name: "document-open"
                        text: qsTr("Choose…")
                        onClicked: selfAvatarDialog.open()
                    }
                    QQC2.Button {
                        Layout.columnSpan: Desktop.phone ? 2 : 1
                        icon.name: "edit-clear"
                        text: qsTr("Use the account's")
                        enabled: Settings.selfAvatar !== ""
                        onClicked: Settings.clearSelfAvatar()
                    }
                }
                QQC2.Label {
                    visible: dialog.badAvatar
                    text: qsTr("That picture can't be read.")
                    color: Kirigami.Theme.negativeTextColor
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Shown beside your own messages on every network, in place of the account's picture. It stays on this device; your contacts don't see it.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }

                FitRow {
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    QQC2.Label { text: qsTr("Bubble look:") }
                    QQC2.ComboBox {
                        Layout.fillWidth: Desktop.phone
                        model: [qsTr("Flat"), qsTr("3D")]
                        currentIndex: Settings.bubbleStyle
                        onActivated: index => Settings.bubbleStyle = index
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Label { text: qsTr("Rounded corners:") }
                    QQC2.Slider {
                        Layout.fillWidth: true
                        from: 0.2
                        to: 1.25
                        value: Settings.bubbleRounding
                        onMoved: Settings.bubbleRounding = value
                    }
                }
                FitRow {
                    Layout.fillWidth: true
                    LongSwitch {
                        id: scatter
                        text: qsTr("Scattered bubbles")
                        checked: Settings.bubbleTilt > 0
                        onToggled: Settings.bubbleTilt = checked ? 15 : 0
                    }
                    QQC2.Slider {
                        Layout.fillWidth: true
                        enabled: Settings.bubbleTilt > 0
                        from: 1
                        to: 30
                        stepSize: 1
                        value: Math.max(1, Settings.bubbleTilt)
                        onMoved: Settings.bubbleTilt = value
                    }
                    QQC2.Label {
                        text: qsTr("up to %1°").arg(Settings.bubbleTilt > 0 ? Settings.bubbleTilt : 0)
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 4
                    }
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Each bubble leans its own random way, by an angle up to the one set here; a message keeps its angle. Long bubbles lean less, and each gets the room it needs, so none covers another.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }

                LongSwitch {
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    text: qsTr("Animated stickers and emoji")
                    checked: Settings.animatedStickers
                    onToggled: Settings.animatedStickers = checked
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Off: stickers and big emoji show their still picture. Less work for the processor and the graphics card in chats full of stickers, and a way round glitches some graphics drivers show where a picture keeps changing.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }

                }
                }

                PageLoader {
                at: 1
                sourceComponent: SettingsPage {
                // -------------------------------------------------------- skins
                SectionTitle {
                    text: qsTr("Skins")
                }
                SectionLine {}
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("A skin gives the app its own colours, whatever the desktop's are, and may bring bubbles, a chat background and a sound. These can still be changed on their own pages; “System” brings back what was set before.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }
                Flow {
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    spacing: Kirigami.Units.smallSpacing
                    Repeater {
                        model: Skins.skins
                        delegate: SkinCard {
                            required property var modelData
                            skin: modelData
                        }
                    }
                }
                Flow {
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    spacing: Kirigami.Units.smallSpacing
                    QQC2.Button {
                        readonly property var worn: Skins.skins.find(s => s.id === Skins.active)
                        readonly property bool mine: worn !== undefined && !worn.builtin
                        icon.name: "color-management"
                        width: Math.min(implicitWidth, parent.width)
                        text: mine ? qsTr("Edit this skin…") : qsTr("Make a skin from this one…")
                        onClicked: dialog.editSkin(Skins.active, mine ? worn.name : "")
                    }
                    QQC2.Button {
                        icon.name: "document-import"
                        text: qsTr("Install from a file…")
                        onClicked: skinDialog.open()
                    }
                    QQC2.Button {
                        icon.name: "document-save-as"
                        width: Math.min(implicitWidth, parent.width)
                        text: qsTr("Save my look as a skin…")
                        onClicked: skinName.open()
                    }
                    QQC2.Button {
                        readonly property var worn: Skins.skins.find(s => s.id === Skins.active)
                        icon.name: "edit-delete"
                        text: qsTr("Remove this skin")
                        visible: worn !== undefined && !worn.builtin
                        onClicked: skinRemove.open()
                    }
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: Skins.error !== ""
                    wrapMode: Text.Wrap
                    text: Skins.error
                    color: Kirigami.Theme.negativeTextColor
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Takes .kmskin files and KDE colour schemes (.colors), such as those on store.kde.org. A skin holds colours, pictures and sounds only, no programs.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }
                PromptBox {
                    id: skinRemove
                    parent: dialog.overlay
                    title: qsTr("Remove this skin?")
                    subtitle: qsTr("The app goes back to the system's colours and what was set before. The skin's file isn't kept.")
                    standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
                    onAccepted: Skins.remove(Skins.active)
                }
                PromptBox {
                    id: skinName
                    parent: dialog.overlay
                    title: qsTr("Save my look as a skin")
                    standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
                    onAccepted: {
                        skinExportDialog.skinName = nameField.text.trim() || qsTr("My skin");
                        skinExportDialog.open();
                    }
                    ColumnLayout {
                        QQC2.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: qsTr("The colours, the bubbles, the chat background and the sound go into one file, to keep or to give to others.")
                        }
                        QQC2.TextField {
                            id: nameField
                            Layout.fillWidth: true
                            placeholderText: qsTr("Name of the skin")
                            maximumLength: 60
                        }
                    }
                }
                }
                }

                PageLoader {
                at: 2
                sourceComponent: SettingsPage {
                // ------------------------------------------------------- link previews
                SectionTitle {
                    text: qsTr("Link previews")
                }
                SectionLine {}
                FitRow {
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    QQC2.Label { text: qsTr("Link previews:") }
                    QQC2.ComboBox {
                        Layout.fillWidth: Desktop.phone
                        model: [qsTr("Only from the sender"), qsTr("Fetched from known sites"), qsTr("Fetched from any site")]
                        currentIndex: Settings.linkPreviews
                        onActivated: index => Settings.linkPreviews = index
                    }
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("A link without a preview from the sender's app can get one fetched by Kmessaging: a picture and a title from the site. The site then sees your IP address when the message shows up, even if you don't open the link. Known sites: YouTube, Facebook, Instagram, TikTok, X, Reddit, Vimeo, Spotify, Wikipedia, GitHub, and your own below.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }

                QQC2.Label {
                    text: qsTr("Your own known sites:")
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    enabled: Settings.linkPreviews === 1
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing
                    enabled: Settings.linkPreviews === 1
                    visible: Settings.linkPreviewSites.length > 0
                    Repeater {
                        model: Settings.linkPreviewSites
                        delegate: Kirigami.Chip {
                            required property string modelData
                            text: modelData
                            checkable: false
                            closable: true
                            onRemoved: Settings.removeLinkPreviewSite(modelData)
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    enabled: Settings.linkPreviews === 1
                    QQC2.TextField {
                        id: siteField
                        Layout.fillWidth: true
                        placeholderText: qsTr("A site or a link from it, e.g. news.ycombinator.com")
                        onAccepted: addSite.clicked()
                        onTextChanged: siteError.visible = false
                    }
                    QQC2.Button {
                        id: addSite
                        text: qsTr("Add")
                        icon.name: "list-add"
                        enabled: siteField.text.trim().length > 0
                        onClicked: {
                            if (Settings.addLinkPreviewSite(siteField.text))
                                siteField.clear();
                            else
                                siteError.visible = true;
                        }
                    }
                }
                QQC2.Label {
                    id: siteError
                    visible: false
                    text: qsTr("That isn't a site's address.")
                    color: Kirigami.Theme.negativeTextColor
                    font: Kirigami.Theme.smallFont
                }

                // ------------------------------------------------------- sending media
                SectionTitle {
                    text: qsTr("Sending photos and videos")
                    follows: true
                }
                SectionLine { visible: Desktop.phone }
                FitRow {
                    QQC2.Label { text: qsTr("Default quality:") }
                    QQC2.ComboBox {
                        Layout.fillWidth: Desktop.phone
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
                        "NVENC": "NVIDIA NVENC", "AMF": "AMD AMF", "QSV": "Intel Quick Sync (QSV)", "VA-API": "VA-API", "MediaCodec": "MediaCodec",
                        "x264": qsTr("x264 (software)"), "OpenH264": "OpenH264"
                    })
                    text: !Outbox.videoEncodersProbed ? qsTr("Video encoder: checking…")
                        : Outbox.videoEncoders.length === 0 ? qsTr("Video encoder: none (no H.264 encoder in FFmpeg); videos are sent as they are")
                        : Outbox.videoEncoders.length === 1 ? qsTr("Video encoder: %1").arg(names[Outbox.videoEncoders[0]] || Outbox.videoEncoders[0])
                        : qsTr("Video encoder: %1, then %2").arg(names[Outbox.videoEncoders[0]] || Outbox.videoEncoders[0])
                              .arg(Outbox.videoEncoders.slice(1).map(e => names[e] || e).join(", "))
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }

                // ---------------------------------------- the phone's gallery
                SectionTitle {
                    visible: Qt.platform.os === "android"
                    text: qsTr("Received photos and videos")
                    follows: true
                }
                SectionLine { visible: Qt.platform.os === "android" }
                LongSwitch {
                    visible: Qt.platform.os === "android"
                    checked: Settings.saveToGallery
                    onToggled: Settings.saveToGallery = checked
                    text: qsTr("Save them in the gallery")
                }
                QQC2.Label {
                    visible: Qt.platform.os === "android"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("New ones are kept in the phone's gallery too, in the album Kmessaging, once they show in a chat. Not those of chats with disappearing messages, nor those to be seen once.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }

                // --------------------------------------------------- linked chats
                SectionTitle {
                    text: qsTr("Linked chats")
                    follows: true
                }
                SectionLine {}
                LongSwitch {
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    text: qsTr("Notifications open the linked chat")
                    checked: Settings.notificationsToLinked
                    onToggled: Settings.notificationsToLinked = checked
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("A click on a notification from someone whose chats are linked opens the linked chat. Off: the chat of the network the message came by.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }

                // ---------------------------------------- work in the background
                QtObject {
                    id: background
                    readonly property bool asked: Qt.platform.os === "android"
                    readonly property string maker: Desktop.ownBackgroundSwitch()
                    property bool allowed: true
                    function look() { allowed = Desktop.backgroundAllowed(); }
                    Component.onCompleted: look()
                    property Connections told: Connections {
                        target: Qt.application
                        function onStateChanged() { background.look() }
                    }
                }
                SectionTitle {
                    visible: background.asked
                    text: qsTr("Work in the background")
                    follows: true
                }
                SectionLine { visible: background.asked }
                QQC2.Label {
                    // (where the maker has a switch too, that one decides)
                    visible: background.asked && !(background.allowed && background.maker !== "")
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    wrapMode: Text.Wrap
                    text: background.allowed ? qsTr("The phone lets Kmessaging work in the background: messages come also while it is closed.")
                                             : qsTr("The phone may put Kmessaging to sleep after a while, and then no messages come until it is opened.")
                }
                QQC2.Button {
                    visible: background.asked && !background.allowed
                    text: qsTr("Allow…")
                    onClicked: Desktop.askBackground()
                }
                QQC2.Label {
                    visible: background.maker !== ""
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    wrapMode: Text.Wrap
                    text: qsTr("%1 phones also have a switch of their own, off at first. Without it the app is stopped soon after the screen goes dark, and messages come late. Open the app's details, tap “Battery usage” and turn on “Allow background activity”.").arg(background.maker)
                }
                QQC2.Button {
                    visible: background.maker !== ""
                    text: qsTr("Open the app's details…")
                    onClicked: Desktop.openAppDetails()
                }

                // ------------------------------------------------- deleted messages
                SectionTitle {
                    text: qsTr("Deleted messages")
                    follows: true
                }
                SectionLine {}
                LongSwitch {
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    text: qsTr("Hide “This message was deleted”")
                    checked: Settings.hideDeleted
                    onToggled: Settings.hideDeleted = checked
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Bubbles left by messages deleted for everyone, yours and other people's, are not shown in the chats, nor as the last message in the chat list. Turned off again, they come back.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }
                QQC2.Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("Speed at which a deleted bubble falls apart:"); Layout.topMargin: Kirigami.Units.smallSpacing }
                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Slider {
                        Layout.fillWidth: true
                        // 25% .. 400%, with 100% in the middle: each step
                        // is as much faster than the one before
                        from: -1
                        to: 1
                        stepSize: 0.1
                        value: Math.log(Settings.dustSpeed) / Math.log(4)
                        onMoved: Settings.dustSpeed = Math.pow(4, value)
                        onPressedChanged: if (!pressed) dustSample.play()
                    }
                    QQC2.Label {
                        text: Math.round(Settings.dustSpeed * 100) + "%"
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 2.5
                    }
                    QQC2.ToolButton {
                        icon.name: "edit-undo"
                        display: QQC2.AbstractButton.IconOnly
                        text: qsTr("Reset to 100%")
                        enabled: Settings.dustSpeed !== 1
                        onClicked: { Settings.dustSpeed = 1; dustSample.play(); }
                        QQC2.ToolTip.text: text
                        QQC2.ToolTip.visible: hovered
                    }
                }
                // a bubble to see it on
                Item {
                    id: dustSample
                    Layout.fillWidth: true
                    implicitHeight: Kirigami.Units.gridUnit * 5
                    readonly property bool works: Motion.on && GraphicsInfo.api !== GraphicsInfo.Software
                    function play() {
                        if (!works)
                            return;
                        back.stop();
                        sampleDust.active = false;
                        sampleBubble.opacity = 1;
                        sampleDust.active = true;
                    }
                    Rectangle {
                        id: sampleBubble
                        anchors.right: parent.right
                        anchors.rightMargin: Kirigami.Units.largeSpacing
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: Kirigami.Units.largeSpacing
                        width: sampleText.implicitWidth + Kirigami.Units.largeSpacing * 3
                        height: sampleText.implicitHeight + Kirigami.Units.largeSpacing * 2
                        radius: Kirigami.Units.cornerRadius * 2
                        color: Settings.ownBubble.valid ? Settings.ownBubble
                                                        : Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(Kirigami.Theme.highlightColor, 0.28))
                        Text {
                            id: sampleText
                            anchors.centerIn: parent
                            text: dustSample.works ? qsTr("Click to see it 👋") : Settings.animations ? qsTr("Animations are off in the system") : qsTr("Animations are off")
                            color: Settings.ownBubble.valid ? Settings.textOn(Settings.ownBubble) : Kirigami.Theme.textColor
                            font.pixelSize: Settings.chatPixelSize
                        }
                        TapHandler { onTapped: if (!sampleDust.active) dustSample.play() }
                        NumberAnimation on opacity { id: back; running: false; from: 0; to: 1; duration: Motion.ms(200) }
                    }
                    Loader {
                        id: sampleDust
                        active: false
                        x: sampleBubble.x - 4
                        y: sampleBubble.y - 4
                        sourceComponent: DustEffect {
                            source: sampleBubble
                            area: Qt.rect(-4, -4, sampleBubble.width + 8, sampleBubble.height + 8)
                            direction: -1
                            duration: 1900 * Motion.system / Settings.dustSpeed
                            onFinished: { sampleBubble.opacity = 0; sampleDust.active = false; back.start(); }
                        }
                    }
                }
                }
                }

                PageLoader {
                at: 3
                sourceComponent: SettingsPage {
                // -------------------------------------------------------- sound
                Loader {
                    Layout.fillWidth: true
                    active: dialog.visible && dialog.categories[dialog.page].icon === "preferences-desktop-sound"
                    source: "AudioPage.qml"
                }
                SectionTitle {
                    text: qsTr("New message sound")
                    follows: true
                }
                SectionLine {}
                FitRow {
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    QQC2.Label { text: qsTr("Sound:") }
                    SoundBox { Layout.fillWidth: true }
                    QQC2.Button {
                        icon.name: "media-playback-start"
                        text: qsTr("Play")
                        enabled: Sounds.sound !== "system" && Sounds.sound !== "silent"
                        onClicked: Sounds.preview("")
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Label { text: qsTr("Volume:") }
                    QQC2.Slider {
                        Layout.fillWidth: true
                        value: Sounds.volume
                        onMoved: Sounds.volume = value
                        onPressedChanged: if (!pressed) Sounds.preview("")
                    }
                    QQC2.Label {
                        text: Math.round(Sounds.volume * 100) + "%"
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 2.5
                    }
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing
                    QQC2.Button {
                        icon.name: "document-open"
                        text: qsTr("Add my own…")
                        onClicked: soundDialog.open()
                    }
                    QQC2.Button {
                        icon.name: "edit-delete"
                        text: qsTr("Remove this one")
                        visible: Sounds.sound.startsWith("file:")
                        onClicked: Sounds.removeFile(Sounds.sound)
                    }
                }
                QQC2.Label {
                    visible: dialog.badSound
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("That file can't be used (sounds may have up to 10 MB).")
                    color: Kirigami.Theme.negativeTextColor
                }

                SectionTitle {
                    text: qsTr("For each network")
                    follows: true
                }
                SectionLine {}
                GridLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    columns: 2
                    Repeater {
                        model: dialog.networks
                        delegate: RowLayout {
                            required property var modelData
                            Layout.columnSpan: 2
                            Layout.fillWidth: true
                            NetworkIcon { service: modelData.id }
                            QQC2.Label {
                                text: modelData.name + ":"
                                Layout.preferredWidth: Math.max(implicitWidth, Kirigami.Units.gridUnit * 6)
                            }
                            SoundBox {
                                Layout.fillWidth: true
                                service: modelData.id
                            }
                        }
                    }
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("“The system's sound” is the one set in the desktop's own notification settings. With “Do not disturb” on in Plasma, no sound is played.")
                    visible: Qt.platform.os !== "windows" && !Desktop.phone
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }
                }
                }

                PageLoader {
                at: 4
                sourceComponent: SettingsPage {
                // ------------------------------------------------------- typing
                SectionTitle {
                    text: qsTr("Typing")
                }
                SectionLine {}

                // (a phone's keyboard checks the spelling itself)
                LongSwitch {
                    visible: !Desktop.phone
                    checked: Settings.spellcheck
                    onToggled: Settings.spellcheck = checked
                    text: qsTr("Spell checking")
                }
                LongSwitch {
                    visible: !Desktop.phone
                    enabled: Settings.spellcheck
                    checked: Settings.spellAutoLanguage
                    onToggled: Settings.spellAutoLanguage = checked
                    text: qsTr("Detect the language of each sentence")
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    visible: !Desktop.phone
                    text: qsTr("To guess the language, the dictionaries of all installed languages are loaded and stay in memory (with many installed, hundreds of MB). Off: the default language only.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    visible: !Desktop.phone
                    text: qsTr("Suggestions and the language are in the right-click menu of the message field. Set the default language in System Settings → Spell Check. Dictionaries come from hunspell packages (e.g. hunspell-en_gb).")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }
                LongSwitch {
                    checked: Settings.emojiHints
                    onToggled: Settings.emojiHints = checked
                    text: qsTr("Suggest emoji while typing")
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Emoji matching the word you type (e.g. “love”, “cat”) show above the message field. Type a colon to look one up: “:heart”, “:joy”. Tab puts the chosen one in place of the word.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }
                }
                }

                PageLoader {
                at: 5
                sourceComponent: SettingsPage {
                // ------------------------------------------------------ startup
                SectionTitle {
                    text: qsTr("Autostart")
                }
                SectionLine {}

                LongSwitch {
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
                }
                }

                PageLoader {
                at: 6
                sourceComponent: SettingsPage {
                // ------------------------------------------------------- accounts
                RowLayout {
                    readonly property bool sectionPart: true
                    NetworkIcon { service: "telegram" }
                    SectionTitle {
                        text: qsTr("Telegram")
                    }
                }
                SectionLine {}
                FitRow {
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: Telegram.ready ? qsTr("Logged in. Chats, files and the login stay in %1.").arg(Telegram.folder)
                                             : qsTr("Not logged in.")
                    }
                    QQC2.Button {
                        visible: Telegram.ready
                        text: qsTr("Log out")
                        icon.name: "system-log-out"
                        onClicked: logoutConfirm.open()
                    }
                }
                PromptBox {
                    // in this window, not the main one Kirigami would pick
                    parent: dialog.overlay
                    id: logoutConfirm
                    title: qsTr("Log out of Telegram?")
                    subtitle: qsTr("This computer stops receiving your Telegram messages; its chats and files are deleted here.")
                    standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
                    onAccepted: Telegram.logOut()
                }

                // ------------------------------------------------- Session
                RowLayout {
                    readonly property bool sectionPart: true
                    visible: SessionNet.available
                    Layout.topMargin: dialog.sectionGap
                    NetworkIcon { service: "session" }
                    SectionTitle {
                        text: "Session"
                    }
                }
                SectionLine { visible: SessionNet.available }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    visible: SessionNet.available && !SessionNet.ready
                    text: qsTr("No account on this device.")
                }
                GridLayout {
                    Layout.fillWidth: true
                    visible: SessionNet.ready
                    columns: Desktop.phone ? 1 : 2
                    columnSpacing: Kirigami.Units.largeSpacing
                    QQC2.Label { text: qsTr("Name:") }
                    RowLayout {
                        Layout.fillWidth: true
                        QQC2.TextField {
                            id: sessionName
                            Layout.fillWidth: true
                            text: SessionNet.displayName
                            maximumLength: 100
                            onAccepted: SessionNet.setDisplayName(text)
                        }
                        QQC2.Button {
                            text: qsTr("Save")
                            enabled: sessionName.text.trim() !== SessionNet.displayName && sessionName.text.trim() !== ""
                            onClicked: SessionNet.setDisplayName(sessionName.text)
                        }
                    }
                    QQC2.Label { text: qsTr("Session ID:") }
                    RowLayout {
                        Layout.fillWidth: true
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: SessionNet.sessionId
                            font.family: "monospace"
                            wrapMode: Text.WrapAnywhere
                        }
                        QQC2.ToolButton {
                            icon.name: "edit-copy"
                            display: QQC2.AbstractButton.IconOnly
                            text: qsTr("Copy")
                            QQC2.ToolTip.text: text
                            QQC2.ToolTip.visible: hovered
                            onClicked: Desktop.copyText(SessionNet.sessionId)
                        }
                    }
                }
                FitRow {
                    visible: SessionNet.ready
                    QQC2.Button {
                        text: qsTr("Show recovery password")
                        icon.name: "password-show-on"
                        onClicked: {
                            recoveryDialog.words = SessionNet.recoveryPassword();
                            recoveryDialog.open();
                        }
                    }
                    Filler {}
                    QQC2.Button {
                        text: qsTr("Log out")
                        icon.name: "system-log-out"
                        onClicked: sessionLogoutConfirm.open()
                    }
                }
                PromptBox {
                    // in this window, not the main one Kirigami would pick
                    parent: dialog.overlay
                    id: recoveryDialog
                    property string words: ""
                    title: qsTr("Recovery password")
                    subtitle: words !== ""
                        ? qsTr("These words are your account: with them, anyone can read your messages. Keep them somewhere safe, and use them to bring the account back on another device.") + "\n\n" + words
                        : qsTr("The recovery password is hidden on this device.")
                    standardButtons: Kirigami.Dialog.Close
                    customFooterActions: [
                        Kirigami.Action {
                            text: qsTr("Copy")
                            icon.name: "edit-copy"
                            enabled: recoveryDialog.words !== ""
                            onTriggered: Desktop.copyText(recoveryDialog.words)
                        }
                    ]
                    onClosed: words = ""
                }
                PromptBox {
                    // in this window, not the main one Kirigami would pick
                    parent: dialog.overlay
                    id: sessionLogoutConfirm
                    title: qsTr("Log out of Session?")
                    subtitle: qsTr("This computer forgets the account: its chats and messages here are deleted. Without the recovery password the account cannot be brought back.")
                    standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
                    onAccepted: SessionNet.logout()
                }
                }
                }

                // ---------------------------------------------------- storage
                PageLoader {
                at: 7
                sourceComponent: SettingsPage {
                    id: storagePage
                    // counted again each time the page is shown
                    onVisibleChanged: if (visible) { Storage.refresh(); Migrations.refresh(); }

                    SectionTitle {
                        text: qsTr("Disk space")
                    }
                    SectionLine {}
                    GridLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: Kirigami.Units.smallSpacing
                        columns: 2
                        columnSpacing: Kirigami.Units.largeSpacing
                        QQC2.Label { Layout.fillWidth: Desktop.phone; wrapMode: Text.Wrap; text: qsTr("App cache:") }
                        QQC2.Label {
                            text: Desktop.formatSize(Storage.cacheBytes)
                            font.weight: Font.DemiBold
                        }
                        QQC2.Label { Layout.fillWidth: Desktop.phone; wrapMode: Text.Wrap; text: qsTr("Telegram's files:") }
                        QQC2.Label {
                            text: Storage.telegramBytes >= 0 ? Desktop.formatSize(Storage.telegramBytes) : qsTr("not logged in")
                            font.weight: Font.DemiBold
                        }
                        QQC2.Label { Layout.fillWidth: Desktop.phone; wrapMode: Text.Wrap; text: qsTr("Accounts' data:") }
                        QQC2.Label {
                            text: Desktop.formatSize(Storage.keptBytes)
                            font.weight: Font.DemiBold
                        }
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("The cache (previews, thumbnails, stickers, attachments) and Telegram's files can be fetched again, so they can be limited and cleared. The accounts' data can't: the message databases and the photos and files from WhatsApp, Messenger, Instagram and Signal, kept as they arrived. It is counted here, never deleted.")
                        color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                        font: Kirigami.Theme.smallFont
                    }

                    SectionTitle {
                        text: qsTr("Limit")
                        follows: true
                    }
                    SectionLine {}
                    GridLayout {
                        columns: Desktop.phone ? 2 : 3
                        Layout.fillWidth: Desktop.phone
                        Layout.topMargin: Kirigami.Units.smallSpacing
                        LongCheckBox {
                            Layout.columnSpan: Desktop.phone ? 2 : 1
                            id: limitOn
                            text: qsTr("Keep the cache and Telegram's files under")
                            checked: Settings.cacheLimitMb > 0
                            onToggled: Settings.cacheLimitMb = checked ? limitGb.value * 1024 : 0
                        }
                        QQC2.SpinBox {
                            id: limitGb
                            enabled: limitOn.checked
                            from: 1
                            to: 1000
                            editable: true
                            value: Settings.cacheLimitMb > 0 ? Math.max(1, Math.round(Settings.cacheLimitMb / 1024)) : 5
                            onValueModified: if (limitOn.checked) Settings.cacheLimitMb = value * 1024
                        }
                        QQC2.Label { Layout.fillWidth: Desktop.phone; text: qsTr("GB") }
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Checked now and every few hours; what has not been used for the longest goes first. Files used in the last hour stay.")
                        color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                        font: Kirigami.Theme.smallFont
                    }

                    RowLayout {
                        Layout.topMargin: Kirigami.Units.largeSpacing
                        QQC2.Button {
                            // (shortened where there is no room)
                            Layout.fillWidth: Desktop.phone
                            Layout.maximumWidth: implicitWidth
                            text: qsTr("Clear cache")
                            icon.name: "edit-clear-all"
                            enabled: !Storage.busy
                            onClicked: clearCacheConfirm.open()
                        }
                        QQC2.BusyIndicator {
                            visible: Storage.busy
                            running: visible
                            Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                        }
                    }
                    // --------------------------------- a newer library's form
                    SectionTitle {
                        text: qsTr("Database migration")
                        follows: true
                    }
                    SectionLine {}
                    LongSwitch {
                        text: qsTr("Ask before changing the databases of Telegram and Session")
                        checked: Migrations.ask
                        onToggled: Migrations.ask = checked
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("An update of the app can bring a newer library that changes a database's form; older versions can't open it then. A copy is always made first and kept for 30 days: an older version offers to go back to it. The bridges' databases (WhatsApp, Messenger, Instagram, Signal) are copied only for the time of the change.")
                        color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                        font: Kirigami.Theme.smallFont
                    }
                    RowLayout {
                        visible: Migrations.copiesBytes > 0
                        QQC2.Label { text: qsTr("Copies: %1").arg(Desktop.formatSize(Migrations.copiesBytes)) }
                        QQC2.Button {
                            text: qsTr("Delete the copies")
                            icon.name: "edit-delete"
                            onClicked: removeCopiesConfirm.open()
                        }
                    }
                    PromptBox {
                        id: removeCopiesConfirm
                        // in this window, not the main one Kirigami would pick
                        parent: dialog.overlay
                        title: qsTr("Delete the copies?")
                        subtitle: qsTr("An older version of the app will not be able to go back to them.")
                        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
                        onAccepted: Migrations.removeCopies()
                    }

                    // --------------------------------- the databases' keys
                    SectionTitle {
                        text: qsTr("Protection")
                        visible: KeyWallet.available || KeyWallet.enabled
                        follows: true
                    }
                    SectionLine { visible: KeyWallet.available || KeyWallet.enabled }
                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: KeyWallet.available || KeyWallet.enabled
                        spacing: Kirigami.Units.smallSpacing
                        LongSwitch {
                            text: qsTr("Keep the keys of Telegram's and Session's databases in the system wallet")
                            checked: KeyWallet.enabled
                            onToggled: {
                                if (checked)
                                    walletConfirm.open();
                                else
                                    KeyWallet.enabled = false;
                                checked = Qt.binding(() => KeyWallet.enabled);
                            }
                        }
                        QQC2.Label {
                            readonly property string where: qsTr("in the wallet")
                            readonly property string file: qsTr("not in the wallet")
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            visible: text !== ""
                            text: [Telegram.ready ? "Telegram: " + (Telegram.keyInWallet ? where : file) : "",
                                   SessionNet.ready ? "Session: " + (SessionNet.keyInWallet ? where : file) : ""]
                                  .filter(t => t !== "").join(" · ")
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            visible: KeyWallet.error !== ""
                            text: KeyWallet.error
                            color: Kirigami.Theme.negativeTextColor
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: qsTr("Someone who copies the app's folder then can't open these messages without the wallet. Downloaded photos and files are not covered, nor is anything of WhatsApp, Messenger, Instagram and Signal.")
                            color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                            font: Kirigami.Theme.smallFont
                        }
                    }
                    PromptBox {
                        id: walletConfirm
                        // in this window, not the main one Kirigami would pick
                        parent: dialog.overlay
                        title: qsTr("Move the keys to the wallet?")
                        subtitle: qsTr("Kmessaging 0.6.4 and older will not open Telegram and Session until you turn this off again. If the wallet is lost, you have to log in to Telegram again, and only the recovery password brings the Session account back: write it down first (Accounts).")
                        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
                        onAccepted: KeyWallet.enabled = true
                    }
                    PromptBox {
                        id: clearCacheConfirm
                        // in this window, not the main one Kirigami would pick
                        parent: dialog.overlay
                        title: qsTr("Clear the cache?")
                        subtitle: qsTr("Previews, thumbnails, stickers and Telegram's downloaded files are deleted; they are fetched again when shown. Messages and the accounts stay.")
                        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
                        onAccepted: Storage.clearCache()
                    }

                    // ------------------------------------ files sent as a link
                    SectionTitle {
                        visible: FileLinks.sent.length > 0
                        text: qsTr("Files on Gofile")
                        follows: true
                    }
                    SectionLine { visible: FileLinks.sent.length > 0 }
                    QQC2.Label {
                        visible: FileLinks.sent.length > 0
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Sent as a link. Gofile deletes them after ten days without a download; deleted here, their links stop working at once.")
                        color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                        font: Kirigami.Theme.smallFont
                    }
                    Repeater {
                        model: FileLinks.sent
                        delegate: RowLayout {
                            id: sentLink
                            required property var modelData
                            Layout.fillWidth: true
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: sentLink.modelData.name
                                    textFormat: Text.PlainText
                                    elide: Text.ElideMiddle
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: Desktop.formatDay(sentLink.modelData.ms) + ", " + Desktop.formatTime(sentLink.modelData.ms) + " · " + sentLink.modelData.link
                                    elide: Text.ElideRight
                                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                                    font: Kirigami.Theme.smallFont
                                }
                            }
                            QQC2.ToolButton {
                                icon.name: "edit-copy"
                                display: Desktop.phone ? QQC2.AbstractButton.TextOnly : QQC2.AbstractButton.TextBesideIcon
                                text: qsTr("Link")
                                onClicked: Desktop.copyText(sentLink.modelData.link)
                                QQC2.ToolTip.text: qsTr("Copy the link")
                                QQC2.ToolTip.visible: hovered
                            }
                            QQC2.ToolButton {
                                visible: sentLink.modelData.password !== ""
                                icon.name: "edit-copy"
                                display: Desktop.phone ? QQC2.AbstractButton.TextOnly : QQC2.AbstractButton.TextBesideIcon
                                text: qsTr("Password")
                                onClicked: Desktop.copyText(sentLink.modelData.password)
                                QQC2.ToolTip.text: qsTr("Copy the password")
                                QQC2.ToolTip.visible: hovered
                            }
                            QQC2.ToolButton {
                                icon.name: "edit-delete"
                                display: QQC2.AbstractButton.IconOnly
                                text: qsTr("Delete from Gofile")
                                onClicked: {
                                    deleteLinkDialog.what = sentLink.modelData;
                                    deleteLinkDialog.open();
                                }
                                QQC2.ToolTip.text: text
                                QQC2.ToolTip.visible: hovered
                            }
                        }
                    }
                    PromptBox {
                        id: deleteLinkDialog
                        property var what: ({})
                        title: qsTr("Delete from Gofile?")
                        subtitle: qsTr("%1 can't be downloaded any more. The message with the link stays in the chat.").arg(what.name || "")
                        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
                        onAccepted: FileLinks.remove(what.id)
                    }
                }
                }

                PageLoader {
                at: 8
                sourceComponent: SettingsPage {
                // -------------------------------------------------------- updates
                SectionTitle {
                    text: qsTr("Updates")
                }
                SectionLine {}

                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    wrapMode: Text.Wrap
                    text: qsTr("Version %1").arg(Updater.currentVersion)
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    visible: !Updater.supported
                    text: Updater.unsupportedReason
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                }
                LongSwitch {
                    visible: Updater.supported
                    checked: Updater.automatic
                    onToggled: Updater.automatic = checked
                    text: Updater.asksPassword ? qsTr("Look for updates and download them automatically")
                                               : qsTr("Download and install updates automatically")
                }
                LongSwitch {
                    visible: Updater.supported && !Updater.asksPassword
                    checked: Updater.devChannel
                    onToggled: Updater.devChannel = checked
                    text: qsTr("Update to development versions (dev) too")
                }
                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    visible: Updater.supported && !Updater.asksPassword && Updater.devChannel
                    type: Kirigami.MessageType.Warning
                    text: qsTr("Development versions are for testing: they can have bugs, lose messages or stop working with an account. The newest version wins, stable or dev; when the other kind is newer, the app goes over to it (Kmessaging ↔ Kmessaging dev) with its accounts, and this install is removed.")
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: Updater.supported && !Updater.asksPassword && Updater.dev && !Updater.devChannel
                    wrapMode: Text.Wrap
                    text: qsTr("Only stable versions: this development version goes over to the stable app (with its accounts) when a newer stable one is out.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: Updater.supported
                    wrapMode: Text.Wrap
                    text: Updater.onPhone
                          ? qsTr("Checked at start and every few hours, by itself only over Wi-Fi (about 260 MB). When you tap “Install…” the phone may ask you to agree, the first time also to allow installing from this app. The app then closes, and a notification opens the new version. Accounts and messages stay. Each file is checked against its signature first.")
                          : Updater.asksPassword
                          ? qsTr("Checked at start and every few hours. A new version is downloaded in the background to the app's own folder; it is installed when you click “Install…” and give the administrator's password. The bridge daemon and the app then start again. Each file is checked against its signature first.")
                          : qsTr("Checked at start and every few hours. A new version is downloaded in the background and goes in when the app quits, or at once with “Restart and update”. Each file is checked against its signature first.")
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }

                FitRow {
                    visible: Updater.supported
                    Layout.topMargin: Kirigami.Units.largeSpacing
                    QQC2.Button {
                        text: qsTr("Check now")
                        icon.name: "view-refresh"
                        enabled: Updater.state !== Updater.Checking && Updater.state !== Updater.Downloading
                                 && Updater.state !== Updater.Verifying && Updater.state !== Updater.Ready
                                 && Updater.state !== Updater.Installing
                        onClicked: Updater.check()
                    }
                    QQC2.Button {
                        visible: Updater.state === Updater.Ready
                        text: Updater.asksPassword ? qsTr("Install…") : qsTr("Restart and update")
                        icon.name: Updater.asksPassword ? "system-software-update" : "system-reboot"
                        onClicked: Updater.restartAndUpdate()
                    }
                    QQC2.BusyIndicator {
                        visible: Updater.state === Updater.Checking || Updater.state === Updater.Verifying
                                 || Updater.state === Updater.Installing
                        running: visible
                        Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                    }
                }
                ProgressLine {
                    Layout.fillWidth: true
                    visible: Updater.state === Updater.Downloading
                    value: Updater.progress
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: Updater.supported && text !== ""
                    wrapMode: Text.Wrap
                    color: Updater.state === Updater.Failed ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.textColor
                    text: {
                        switch (Updater.state) {
                        case Updater.Checking: return qsTr("Checking…");
                        case Updater.UpToDate: return qsTr("This is the newest version.");
                        case Updater.Downloading: return Updater.switching
                            ? (Updater.availableDev ? qsTr("Downloading the development version %1…")
                                                    : qsTr("Downloading the stable version %1…")).arg(Updater.availableVersion)
                            : qsTr("Downloading version %1…").arg(Updater.availableVersion);
                        case Updater.Verifying: return qsTr("Checking the signature of version %1…").arg(Updater.availableVersion);
                        case Updater.Ready: return Updater.switching
                            ? (Updater.availableDev ? qsTr("The development version %1 is ready; it replaces this one when the app quits.")
                                                    : qsTr("The stable version %1 is ready; it replaces this one when the app quits.")).arg(Updater.availableVersion)
                            : (Updater.asksPassword ? qsTr("Version %1 is ready to install.")
                                                    : qsTr("Version %1 is ready; it goes in when the app quits.")).arg(Updater.availableVersion);
                        case Updater.Installing: return qsTr("Installing version %1…").arg(Updater.availableVersion);
                        case Updater.Failed: return Updater.error;
                        default: return "";
                        }
                    }
                }
                QQC2.Label {
                    visible: Updater.supported && !isNaN(Updater.lastCheck.getTime())
                    text: qsTr("Last checked: %1").arg(Updater.lastCheck.toLocaleString(Qt.locale(), Locale.ShortFormat))
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                    font: Kirigami.Theme.smallFont
                }
                Kirigami.UrlButton {
                    visible: Updater.releaseUrl !== ""
                    url: Updater.releaseUrl
                    text: qsTr("What's new in %1").arg(Updater.availableVersion)
                }

                // ------------------------------- the other flavour's accounts
                // (Android keeps each app's data from the other)
                SectionTitle {
                    visible: !Updater.onPhone
                    text: qsTr("Accounts from %1").arg(Updater.otherName)
                    follows: true
                }
                SectionLine { visible: !Updater.onPhone }
                QQC2.Label {
                    visible: !Updater.onPhone
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    wrapMode: Text.Wrap
                    text: Updater.otherHasAccounts
                          ? qsTr("%1 has accounts on this device. They can be moved to this version, all networks at once; the settings are shared by both already.").arg(Updater.otherName)
                          : qsTr("%1 has no accounts on this device.").arg(Updater.otherName)
                }
                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    visible: Updater.otherHasAccounts && Updater.hasOwnAccounts
                    type: Kirigami.MessageType.Warning
                    text: qsTr("This version has accounts of its own: they are set aside (kept in a folder beside, not deleted) and replaced by those of %1.").arg(Updater.otherName)
                }
                QQC2.Button {
                    visible: Updater.otherHasAccounts
                    text: qsTr("Move the accounts here and restart")
                    icon.name: "document-import"
                    onClicked: importConfirm.open()
                }
                PromptBox {
                    id: importConfirm
                    parent: dialog.overlay
                    title: qsTr("Move the accounts from %1?").arg(Updater.otherName)
                    subtitle: qsTr("Kmessaging closes, the accounts are moved and it starts again. %1 will then be logged out of every network.").arg(Updater.otherName)
                    standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
                    onAccepted: Updater.importOtherAccounts()
                }
                // looked at again each time the page is shown
                Component.onCompleted: Updater.refreshAccounts()
                onVisibleChanged: if (visible) Updater.refreshAccounts()
                }
                }

                // ------------------------------------------------------- about
                PageLoader {
                at: 9
                sourceComponent: SettingsPage {
                    id: aboutPage
                    readonly property string project: "https://github.com/DamianKantorski/Kmessaging"

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.largeSpacing * 2
                        Image {
                            Layout.preferredWidth: Desktop.phone ? Kirigami.Units.iconSizes.huge : Kirigami.Units.iconSizes.enormous
                            Layout.preferredHeight: Layout.preferredWidth
                            source: "qrc:/appicons/io.github.damiankantorski.kmessaging" + (Updater.dev ? "-dev" : "") + ".svg"
                            sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio * Settings.uiScale),
                                                Math.ceil(height * Screen.devicePixelRatio * Settings.uiScale))
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: Kirigami.Units.smallSpacing
                            Kirigami.Heading {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                level: 1
                                text: Updater.dev ? "Kmessaging dev" : "Kmessaging"
                            }
                            QQC2.Label {
                                text: qsTr("Version %1").arg(Updater.currentVersion)
                                color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                            }
                        }
                    }

                    QQC2.Label {
                        Layout.fillWidth: true
                        Layout.topMargin: Kirigami.Units.largeSpacing
                        wrapMode: Text.Wrap
                        text: qsTr("WhatsApp, Telegram, Messenger, Instagram, Signal and Session in one native app: chats from every network in one window, side by side when you like.")
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("The accounts connect to the networks straight from this device, with no server in between. Built with Qt and KDE's Kirigami, for Linux and Windows.")
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("An unofficial app, not affiliated with WhatsApp, Telegram, Meta, Signal or Session.")
                        color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                        font: Kirigami.Theme.smallFont
                    }

                    SectionTitle {
                        text: qsTr("Project")
                        follows: true
                    }
                    SectionLine {}
                    QQC2.Label {
                        Layout.fillWidth: true
                        Layout.topMargin: Kirigami.Units.smallSpacing
                        wrapMode: Text.Wrap
                        text: qsTr("Source code, new versions and bug reports are on GitHub:")
                    }
                    Kirigami.UrlButton {
                        url: aboutPage.project
                        // (too long for a phone)
                        text: Desktop.phone ? qsTr("Kmessaging on GitHub") : url
                    }
                    QQC2.Button {
                        text: qsTr("Report a problem…")
                        icon.name: "tools-report-bug"
                        onClicked: {
                            reportLoader.active = true;
                            reportLoader.item.start();
                        }
                    }

                    SectionTitle {
                        text: qsTr("License")
                        follows: true
                    }
                    SectionLine {}
                    QQC2.Label {
                        Layout.fillWidth: true
                        Layout.topMargin: Kirigami.Units.smallSpacing
                        wrapMode: Text.Wrap
                        text: qsTr("Free software under the GNU General Public License, version 3 or later. The bridge daemon (WhatsApp, Messenger, Instagram, Signal) is under the GNU Affero General Public License, version 3 or later.")
                    }
                    Kirigami.UrlButton {
                        url: aboutPage.project + "/blob/main/LICENSE"
                        text: qsTr("The license's text")
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Icons: Nordic-Slot by L4ki (GPL-3.0). Fluent emoji: Microsoft (MIT).")
                        color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                        font: Kirigami.Theme.smallFont
                    }
                }
                }
            }

            Kirigami.Separator { visible: !Desktop.phone; Layout.fillWidth: true }
            QQC2.DialogButtonBox {
                visible: !Desktop.phone // (the arrow above)
                Layout.fillWidth: true
                standardButtons: QQC2.DialogButtonBox.Close
                onRejected: dialog.close()
            }
        }
    }
}
