import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.Shapes
import org.kde.kirigami as Kirigami
import Kmessaging
import "Helpers.js" as H

Item {
    id: del

    required property var item
    required property int index
    required property bool isGroup
    // the message just older than this one, for the day header and grouping
    property var older: ({})
    // the message just newer, to know if this one closes a run (the tail)
    property var newer: ({})
    // a search hit just gone to: the row lights up for a moment
    property bool flashed: false
    Rectangle {
        anchors.fill: parent
        z: -1
        color: Kirigami.Theme.highlightColor
        opacity: del.flashed ? 0.28 : 0
        Behavior on opacity { NumberAnimation { duration: 400 } }
    }
    // pictures for the Adium-style avatar beside the bubble: a direct chat's
    // peer (when the sender row has none) and the account's own
    property string peerAvatar: ""
    property string selfAvatar: ""
    property string selfName: ""

    // of a linked chat: the bubble has its network's colour, the time its mark
    property bool linked: false
    readonly property color netColor: Messenger.colorForId(m.chat_id || "")

    signal contextMenuRequested(var message, Item at)
    signal openMedia(var message)
    // a photo of an album: the viewer steps through that album
    signal openAlbumMedia(var message, var items)

    // spoilers shown in this message (their numbers); a reused delegate
    // drops them with the message they belonged to
    property string revealedIn: ""
    property var revealedList: []
    readonly property var revealed: revealedIn === m.id ? revealedList : []
    function openLink(link) {
        if (link.startsWith("spoiler:")) {
            const n = parseInt(link.slice(8));
            revealedList = (revealedIn === m.id ? revealedList : []).concat([n]);
            revealedIn = m.id;
        } else if (link.startsWith("tg-user:")) {
            // a mention of someone without a public name: their chat
            Messenger.callOn("telegram", "chat_ensure_direct", {user_id: link.slice(8)}, (res, err) => {
                if (res && res.chat_id)
                    Workspace.openChat(res.chat_id);
            });
        } else {
            Qt.openUrlExternally(link);
        }
    }
    signal replyRequested(var message)

    readonly property var m: item
    readonly property bool mine: m.from_me
    // a link's card: the one the sender's app made, else one fetched here
    // (Settings.linkPreviews; LinkPreviews keeps them)
    readonly property var netPreview: kind === "text_body" && !!m.text_body && !!m.text_body.link_preview
                                      && !!m.text_body.link_preview.title ? m.text_body.link_preview : null
    // Only the delegate containing the completed URL is invalidated. A
    // single preview no longer forces every visible message to reevaluate.
    property int previewRevision: 0
    Connections {
        target: LinkPreviews
        enabled: del.kind === "text_body"
        function onPreviewReady(url) {
            if (url === LinkPreviews.urlForText(del.m.text || ""))
                del.previewRevision++
        }
    }
    readonly property var fetchedPreview: !netPreview && !m.revoked && kind === "text_body" && Settings.linkPreviews > 0
                                          ? (previewRevision, LinkPreviews.forText(m.text || "", Settings.linkPreviews, Settings.linkPreviewSites)) : ({})
    readonly property var preview: netPreview ? netPreview : (fetchedPreview && fetchedPreview.title ? fetchedPreview : null)
    readonly property bool system: m.body_case === "system"
    readonly property string kind: m.body_case
    readonly property bool visual: H.isVisual(kind)
    // a picture's bubble: a photo, a video, or an album of them
    readonly property bool pictures: visual || kind === "album"
    readonly property bool sticker: kind === "sticker"
    // an emote sent on its own: like a big emoji, without a bubble
    readonly property bool emote: !!bodyLoader.item && bodyLoader.item.isEmote && !m.text
    readonly property bool jumbo: kind === "text_body" && !m.reply_to && Desktop.isJumbo(m.text)
    // strings here use qsTranslate with this file's context: qsTr has to work
    // the context out from the file name on every call, once per bubble
    readonly property bool showDay: !older.t_ms || !Desktop.sameDay(older.t_ms, m.t_ms)
    // b follows a in one run: same sender, same day, within five minutes
    function joins(a, b) {
        return !!a.t_ms && !!b.t_ms && !!a.sender && !!b.sender && a.sender.id === b.sender.id && a.chat_id === b.chat_id
               && a.body_case !== "system" && b.body_case !== "system"
               && Desktop.sameDay(a.t_ms, b.t_ms) && (b.t_ms - a.t_ms) < 5 * 60 * 1000;
    }
    // consecutive messages of one sender sit close together
    readonly property bool continued: joins(older, m)
    // the last bubble of a run wears the tail (as in iMessage / BlueBubbles)
    readonly property bool tailed: !system && !joins(m, newer)
    readonly property bool showSender: isGroup && !mine && !system && !continued
    // the sender's picture beside the bubble, on the first of a run
    readonly property bool withAvatar: !system && (mine ? Settings.bubbleAvatars === 2 : Settings.bubbleAvatars >= 1)
    readonly property real avatarSize: Math.round(Settings.chatPixelSize * 2.4)
    readonly property real avatarSlot: withAvatar ? avatarSize + Kirigami.Units.smallSpacing : 0
    // the tail: how far it reaches out of the bubble and the corner it replaces
    readonly property real tailOut: Math.round(Settings.chatPixelSize * 0.6)
    readonly property real tailR: Math.round(Settings.chatPixelSize * Settings.bubbleRounding)
    readonly property real edge: Kirigami.Units.largeSpacing + tailOut
    readonly property real maxBubble: Math.min(width * (Desktop.phone ? 0.85 : 0.75), Kirigami.Units.gridUnit * 32) - avatarSlot - tailOut

    // the bubble's colour (Settings, or the colour scheme's) and the inks
    // that stay readable on it
    readonly property bool customBubble: linked || (mine ? Settings.ownBubble.valid : Settings.otherBubble.valid)
    readonly property color bubbleColor: linked ? Qt.tint(themeBackground, Qt.alpha(netColor, mine ? 0.78 : 0.34)) : mine
        ? (Settings.ownBubble.valid ? Settings.ownBubble : Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(Kirigami.Theme.highlightColor, 0.28)))
        : (Settings.otherBubble.valid ? Settings.otherBubble : del.themeAltBackground)
    readonly property color ink: customBubble ? Settings.textOn(bubbleColor) : Kirigami.Theme.textColor
    readonly property color dimInk: customBubble ? Settings.dimTextOn(bubbleColor) : Qt.alpha(Kirigami.Theme.textColor, 0.75)
    readonly property color linkInk: customBubble ? Settings.linkOn(bubbleColor, Kirigami.Theme.linkColor) : Kirigami.Theme.linkColor
    // the theme, read once here: every nested item that touched
    // Kirigami.Theme would get its own attached theme object, built anew
    // for each bubble scrolled into view
    readonly property color themeText: Kirigami.Theme.textColor
    readonly property color themeBackground: Kirigami.Theme.backgroundColor
    readonly property color themeAltBackground: Kirigami.Theme.alternateBackgroundColor
    readonly property color themeNeutral: Kirigami.Theme.neutralTextColor
    readonly property color themeNegative: Kirigami.Theme.negativeTextColor
    readonly property string themeFamily: Kirigami.Theme.defaultFont.family
    readonly property font bodyFont: Qt.font({family: Kirigami.Theme.defaultFont.family, pixelSize: Settings.chatPixelSize})
    readonly property font smallFont: Qt.font({family: Kirigami.Theme.defaultFont.family, pixelSize: Settings.chatSmallPixelSize})

    implicitHeight: column.implicitHeight
    height: folding < 0 ? implicitHeight : foldedFrom + ((vanishing ? 0 : implicitHeight) - foldedFrom) * folding

    // Deleted, a bubble falls to dust. The list holds its row (MessageGroups)
    // until then: what the network makes of it comes to light after, the
    // rows around closing up, or the mark that it was deleted in its place.
    property var groups: null
    property string crumblingId: ""
    property bool vanishing: false
    property real foldedFrom: 0
    // 0 the row as it was .. 1 as it will be; -1 nothing of the kind
    property real folding: -1
    z: crumblingId !== "" ? 5 : 0
    readonly property bool canCrumble: !system && !!groups && Kirigami.Units.longDuration > 1
                                       && GraphicsInfo.api !== GraphicsInfo.Software
    // (as fast as the system's animations are set to be, and the app's settings)
    readonly property real tempo: Math.max(0.4, Math.min(2, Kirigami.Units.longDuration / 200)) / Settings.dustSpeed
    function crumble() {
        foldedFrom = height;
        crumblingId = m.id;
        dustLoader.active = true;
        settling.restart();
    }
    function crumbled() {
        settling.stop();
        closing.stop();
        dustLoader.active = false;
        crumblingId = "";
        vanishing = false;
        folding = -1;
    }
    Timer {
        id: settling
        interval: 1550 * del.tempo
        onTriggered: {
            del.vanishing = del.groups.fate(del.crumblingId) !== "revoked";
            del.folding = 0;
            if (!del.vanishing) {
                dustLoader.item.showSource = true;
                del.groups.release(del.crumblingId);
            }
            closing.start();
        }
    }
    NumberAnimation {
        id: closing
        target: del
        property: "folding"
        from: 0
        to: 1
        duration: 1050 * del.tempo
        easing.type: Easing.InOutCubic
        onFinished: del.closed()
    }
    // both the dust gone and the row closed up
    function closed() {
        if (closing.running || dustLoader.active)
            return;
        if (vanishing)
            groups.release(crumblingId);
        else
            crumbled();
    }
    Connections {
        target: del.groups
        enabled: del.crumblingId !== ""
        // still here: it could not be deleted, or its mark came late
        function onUnheld(id) {
            if (id === del.crumblingId && (del.vanishing || del.folding < 0))
                del.crumbled();
        }
    }
    ListView.onPooled: {
        if (crumblingId !== "") {
            groups.release(crumblingId);
            crumbled();
        }
    }
    Loader {
        id: dustLoader
        active: false
        z: 20
        property point at
        x: at.x
        // the row closes up from above: its lower edge stays
        y: at.y + (del.folding < 0 ? 0 : del.height - del.foldedFrom)
        sourceComponent: DustEffect {
            readonly property real edge: del.tailOut + 8 + bubble.tiltRoom
            source: bubbleColumn
            area: Qt.rect(0, 0, 0, 0)
            direction: del.mine ? -1 : 1
            duration: 3125 * del.tempo
            Component.onCompleted: {
                area = Qt.rect(-edge, -edge, bubbleColumn.width + edge * 2, bubbleColumn.height + edge * 2);
                dustLoader.at = bubbleColumn.mapToItem(del, -edge, -edge);
            }
            onFinished: {
                dustLoader.active = false;
                del.closed();
            }
        }
    }

    ColumnLayout {
        id: column
        opacity: del.vanishing ? 1 - del.folding : 1
        width: parent.width
        spacing: Kirigami.Units.smallSpacing

        // day header
        Rectangle {
            visible: del.showDay
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: Kirigami.Units.largeSpacing
            radius: Kirigami.Units.cornerRadius
            color: del.themeAltBackground
            implicitWidth: dayLabel.implicitWidth + Kirigami.Units.largeSpacing * 2
            implicitHeight: dayLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
            Text {
                id: dayLabel
                anchors.centerIn: parent
                text: Desktop.formatDay(del.m.t_ms)
                font: del.smallFont
                color: Qt.alpha(del.themeText, 0.75)
            }
        }

        // a system line: joined, left, changed the subject, the timer...
        Rectangle {
            visible: del.system
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: del.width * 0.8
            implicitWidth: sysLabel.implicitWidth + Kirigami.Units.largeSpacing * 2
            implicitHeight: sysLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
            radius: Kirigami.Units.cornerRadius
            color: del.themeAltBackground
            Text {
                id: sysLabel
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.Layout.maximumWidth - Kirigami.Units.largeSpacing * 2)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: del.system ? (del.m.system.text || del.m.fallback) : ""
                font: del.smallFont
                color: Qt.alpha(del.themeText, 0.75)
                textFormat: Text.PlainText
            }
        }

        Item {
            visible: !del.system
            Layout.fillWidth: true
            Layout.topMargin: del.continued ? Math.round(Kirigami.Units.smallSpacing * 0.75) : Kirigami.Units.largeSpacing
            implicitHeight: Math.max(bubbleColumn.implicitHeight, del.withAvatar && !del.continued ? del.avatarSize : 0)

            HoverHandler { id: rowHover }

            // the hover actions beside the bubble: reply, more. Made only while
            // hovered: every styled control is its own rendered image
            Loader {
                z: 10
                active: rowHover.hovered && !del.m.revoked && del.crumblingId === ""
                y: Math.max(0, (bubble.height - height) / 2)
                x: del.mine ? bubbleColumn.x - width : bubbleColumn.x + bubbleColumn.width
                sourceComponent: Row {
                QQC2.ToolButton {
                    icon.name: "mail-reply-sender"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTranslate("MessageDelegate", "Reply")
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: del.replyRequested(del.m)
                }
                QQC2.ToolButton {
                    icon.name: "overflow-menu"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTranslate("MessageDelegate", "More")
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: del.contextMenuRequested(del.m, bubble)
                }
            }
            }

            // made only when on and only on the first bubble of a run
            Loader {
                active: del.withAvatar && !del.continued
                width: del.avatarSize
                height: del.avatarSize
                x: del.mine ? parent.width - width - Kirigami.Units.largeSpacing : Kirigami.Units.largeSpacing
                sourceComponent: Avatar {
                    readonly property var who: del.m.sender || ({})
                    path: del.mine ? (Settings.selfAvatar || del.selfAvatar || who.avatar_path || "")
                                   : (who.avatar_path || del.peerAvatar)
                    name: del.mine ? (del.selfName || who.name || "") : (who.name || who.phone || "")
                    implicitWidth: del.avatarSize
                }
            }

            ColumnLayout {
                id: bubbleColumn
                spacing: 2
                // (the mark of a deleted one, from behind the dust)
                opacity: del.folding >= 0 && !del.vanishing ? del.folding : 1
                x: del.mine ? parent.width - width - del.edge - del.avatarSlot
                            : del.edge + del.avatarSlot
                width: Math.max(bubble.fitWidth, reactionBar.visible ? reactionBar.implicitWidth + Kirigami.Units.smallSpacing * 4 : 0)

                Rectangle {
                    id: bubble
                    readonly property bool bare: del.sticker || del.jumbo || del.emote
                    readonly property real pad: Kirigami.Units.smallSpacing * 1.5
                    // text gets the roomier sides of a chat bubble; pictures
                    // keep a thin frame
                    readonly property real padX: del.pictures || bare ? pad : Math.round(Settings.chatPixelSize * 0.8)
                    readonly property real padY: pad
                    // what the content asks for. Only through Layout.*: the
                    // column lays this out and would overwrite a plain
                    // width binding the first time, freezing the bubble at
                    // its first size (it then ignored a new font size)
                    readonly property real fitWidth: Math.min(del.maxBubble, content.implicitWidth + padX * 2)
                    readonly property real fitHeight: content.implicitHeight + padY * 2

                    Layout.alignment: del.mine ? Qt.AlignRight : Qt.AlignLeft
                    Layout.preferredWidth: fitWidth
                    Layout.minimumWidth: fitWidth
                    Layout.maximumWidth: fitWidth
                    Layout.preferredHeight: fitHeight
                    Layout.minimumHeight: fitHeight
                    Layout.maximumHeight: fitHeight
                    radius: bare ? 0 : del.pictures ? Kirigami.Units.cornerRadius * 2 : Math.min(height / 2, del.tailR)
                    color: bare ? "transparent" : del.bubbleColor
                    // 3D bubbles (Settings.bubbleStyle): lit from above, with a
                    // soft shadow under them. One gradient over the whole bubble
                    // (and on into its tail), lightest at the top edge: the
                    // shine is part of it, so it follows the bubble's shape
                    readonly property bool raised: Settings.bubbleStyle === 1 && !bare
                    readonly property color topColor: Qt.tint(del.bubbleColor, Qt.rgba(1, 1, 1, 0.3))
                    readonly property color glossColor: Qt.tint(del.bubbleColor, Qt.rgba(1, 1, 1, 0.14))
                    readonly property color lowColor: raised ? Qt.tint(del.bubbleColor, Qt.rgba(0, 0, 0, 0.2)) : del.bubbleColor
                    gradient: raised ? shading : null
                    property Gradient shading: Gradient {
                        GradientStop { position: 0; color: bubble.topColor }
                        GradientStop { position: 0.12; color: bubble.glossColor }
                        GradientStop { position: 0.5; color: del.bubbleColor }
                        GradientStop { position: 1; color: bubble.lowColor }
                    }
                    // scattered bubbles (Settings.bubbleTilt): each at its own
                    // angle, the same every time it's drawn
                    rotation: bare ? 0 : Settings.tiltFor(del.m.id || "", fitWidth, fitHeight)
                    // smooth rounded corners (a Rectangle with a radius gets
                    // them by default; this binding had turned them off for
                    // every bubble that isn't tilted)
                    antialiasing: true
                    // the room its corners take, kept free above and below
                    readonly property real tiltRoom: Settings.tiltRoom(rotation, fitWidth, fitHeight)
                    // and 3D bubbles a little air between them, for their shadows
                    readonly property real raisedRoom: raised ? Kirigami.Units.smallSpacing : 0
                    Layout.topMargin: tiltRoom + raisedRoom
                    Layout.bottomMargin: tiltRoom + raisedRoom

                    // the shadow: layers under the bubble (a child with z < 0
                    // is drawn below its parent), wider and fainter outwards
                    Repeater {
                        model: bubble.raised ? 3 : 0
                        delegate: Rectangle {
                            required property int index
                            z: -1
                            x: -index
                            y: 2 + index
                            width: bubble.width + index * 2
                            height: bubble.height + index
                            radius: bubble.radius + index
                            color: Qt.rgba(0, 0, 0, 0.16 - index * 0.04)
                            antialiasing: true
                        }
                    }

                    // the tail: fills the bottom corner on the sender's side
                    // and sweeps out of it; drawn under the content
                    Shape {
                        id: tail
                        visible: del.tailed && !bubble.bare
                        readonly property real r: del.tailR
                        readonly property real e: del.tailOut
                        x: del.mine ? bubble.width - r : -e
                        y: bubble.height - r
                        width: r + e
                        height: r + 1
                        preferredRendererType: Shape.CurveRenderer
                        transform: Scale { origin.x: tail.width / 2; xScale: del.mine ? 1 : -1 }
                        LinearGradient {
                            id: tailShading
                            x1: 0; y1: -(bubble.height - tail.r)
                            x2: 0; y2: tail.r
                            GradientStop { position: 0; color: bubble.topColor }
                            GradientStop { position: 0.12; color: bubble.glossColor }
                            GradientStop { position: 0.5; color: del.bubbleColor }
                            GradientStop { position: 1; color: bubble.lowColor }
                        }
                        ShapePath {
                            strokeWidth: -1
                            fillColor: del.bubbleColor
                            // a 3D bubble's shading goes on into the tail: the
                            // same gradient, laid over the whole bubble's height
                            fillGradient: bubble.raised ? tailShading : null
                            startX: 0; startY: 0
                            PathLine { x: tail.r; y: 0 }
                            PathQuad { controlX: tail.r; controlY: tail.r * 0.75; x: tail.r + tail.e; y: tail.r }
                            PathQuad { controlX: tail.r * 0.55; controlY: tail.r * 1.06; x: 0; y: tail.r }
                        }
                    }

                    // on an album's photo: that one's menu (its own reaction,
                    // download, deleting it alone); elsewhere the message's
                    function menuAt(point) {
                        if (del.kind === "album" && albumLoader.item) {
                            const p = bubble.mapToItem(albumLoader.item, point.x, point.y);
                            const one = albumLoader.item.itemAt(p.x, p.y);
                            if (one) {
                                del.contextMenuRequested(one, bubble);
                                return;
                            }
                        }
                        del.contextMenuRequested(del.m, bubble);
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus // (a finger has no buttons: it would do)
                        onTapped: eventPoint => bubble.menuAt(eventPoint.position)
                    }
                    TapHandler {
                        id: touchMenu
                        acceptedDevices: Desktop.phone ? PointerDevice.AllDevices : PointerDevice.TouchScreen
                        onLongPressed: bubble.menuAt(touchMenu.point.position)
                    }

                    ColumnLayout {
                        id: content
                        x: bubble.padX
                        y: bubble.padY
                        width: bubble.width - bubble.padX * 2
                        spacing: Kirigami.Units.smallSpacing

                        Text {
                            visible: del.showSender
                            text: del.m.sender ? (del.m.sender.name || ("+" + del.m.sender.phone)) : ""
                            color: del.linked ? del.ink : H.colorFor(del.m.sender ? del.m.sender.id : "")
                            font.weight: Font.DemiBold
                            font.pixelSize: Settings.chatPixelSize
                            elide: Text.ElideRight
                            Layout.maximumWidth: del.maxBubble - bubble.padX * 2
                            textFormat: Text.PlainText
                        }

                        Text {
                            visible: del.m.forwarded
                            text: "<i>" + (del.m.forwarded_many ? qsTranslate("MessageDelegate", "↪ Forwarded many times") : qsTranslate("MessageDelegate", "↪ Forwarded")) + "</i>"
                            textFormat: Text.StyledText
                            font: del.smallFont
                            color: del.dimInk
                        }

                        // the quoted message
                        Rectangle {
                            visible: !!del.m.reply_to
                            Layout.fillWidth: true
                            Layout.minimumWidth: Math.min(quoteCol.implicitWidth + Kirigami.Units.largeSpacing * 2, del.maxBubble - bubble.padX * 2)
                            implicitHeight: quoteRow.implicitHeight + Kirigami.Units.smallSpacing * 2
                            radius: Kirigami.Units.cornerRadius
                            color: Qt.alpha(del.ink, 0.07)
                            // on a 3D bubble: pressed into it, shaded from the top
                            gradient: bubble.raised ? sunken : null
                            property Gradient sunken: Gradient {
                                GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.22) }
                                GradientStop { position: 0.35; color: Qt.rgba(0, 0, 0, 0.12) }
                                GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.08) }
                            }
                            clip: true
                            Rectangle {
                                width: 3
                                height: parent.height
                                color: del.linked ? del.ink : del.m.reply_to ? H.colorFor(del.m.reply_to.sender ? del.m.reply_to.sender.id : "") : "transparent"
                            }
                            RowLayout {
                                id: quoteRow
                                anchors.fill: parent
                                anchors.margins: Kirigami.Units.smallSpacing
                                anchors.leftMargin: Kirigami.Units.largeSpacing
                                ColumnLayout {
                                    id: quoteCol
                                    Layout.fillWidth: true
                                    spacing: 0
                                    Text {
                                        text: del.m.reply_to && del.m.reply_to.sender
                                              ? (del.m.reply_to.sender.self ? qsTranslate("MessageDelegate", "You") : (del.m.reply_to.sender.name || del.m.reply_to.sender.phone)) : ""
                                        font.weight: Font.DemiBold
                                        font.pixelSize: Settings.chatSmallPixelSize
                                        color: del.linked ? del.ink : del.m.reply_to ? H.colorFor(del.m.reply_to.sender ? del.m.reply_to.sender.id : "") : "transparent"
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                    Text {
                                        color: del.ink
                                        text: del.m.reply_to ? del.m.reply_to.text : ""
                                        elide: Text.ElideRight
                                        maximumLineCount: 2
                                        wrapMode: Text.Wrap
                                        font: del.smallFont
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                    }
                                }
                                Image {
                                    visible: !!del.m.reply_to && !!del.m.reply_to.thumbnail_path
                                    source: visible ? Desktop.thumbUrl(del.m.reply_to.thumbnail_path) : ""
                                    Layout.preferredWidth: Kirigami.Units.gridUnit * 2
                                    Layout.preferredHeight: Kirigami.Units.gridUnit * 2
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: true
                                    sourceSize: Qt.size(Math.ceil(Kirigami.Units.gridUnit * 2 * Screen.devicePixelRatio),
                                                        Math.ceil(Kirigami.Units.gridUnit * 2 * Screen.devicePixelRatio))
                                }
                            }
                        }

                        // body
                        Loader {
                            id: bodyLoader
                            active: !del.m.revoked && del.visual
                            visible: active
                            sourceComponent: MediaBox {
                                message: del.m
                                maxWidth: Math.min(del.maxBubble - bubble.padX * 2, Kirigami.Units.gridUnit * 18)
                                onOpenRequested: msg => del.openMedia(msg)
                                // an animated emoji's effect spills over the
                                // neighbouring bubbles: drawn above them
                                onEffectRunningChanged: del.z = effectRunning ? 5 : 0
                            }
                        }

                        Loader {
                            id: albumLoader
                            active: !del.m.revoked && del.kind === "album"
                            visible: active
                            sourceComponent: AlbumGrid {
                                message: del.m
                                maxWidth: del.maxBubble - bubble.padX * 2
                                onOpenRequested: msg => del.openAlbumMedia(msg, del.m.album.items)
                            }
                        }

                        Loader {
                            active: !del.m.revoked && del.kind === "document"
                            visible: active
                            Layout.fillWidth: true
                            sourceComponent: DocumentBox { message: del.m; ink: del.ink; dimInk: del.dimInk; smallFont: del.smallFont }
                        }

                        Loader {
                            active: !del.m.revoked && (del.kind === "voice" || del.kind === "audio")
                            visible: active
                            Layout.fillWidth: true
                            sourceComponent: AudioBox { message: del.m; ink: del.ink; dimInk: del.dimInk; smallFont: del.smallFont }
                        }

                        // the words
                        Text {
                            id: textLabel
                            readonly property string plain: {
                                if (del.m.revoked)
                                    return "";
                                if (del.m.text)
                                    return del.m.text;
                                // a kind we don't draw: its one line
                                const drawn = ["text_body", "image", "video", "gif", "sticker", "video_note", "document", "voice", "audio", "album"];
                                return drawn.indexOf(del.kind) < 0 ? del.m.fallback : "";
                            }
                            visible: plain.length > 0 || del.m.revoked
                            Layout.maximumWidth: del.maxBubble - bubble.padX * 2
                            Layout.fillWidth: del.pictures || del.kind === "document" || del.kind === "voice" || del.kind === "audio"
                            readonly property string body: del.m.revoked ? "<i>" + qsTranslate("MessageDelegate", "🚫 This message was deleted") + "</i>"
                                : del.kind === "unsupported" ? "<i>" + H.richText(plain, del.linkInk) + "</i>"
                                : del.m.text_html && plain === del.m.text ? H.styledText(del.m.text_html, del.revealed, del.ink)
                                : H.richText(plain, del.linkInk)
                            // StyledText has no monospace within a line: code
                            // takes the heavier RichText, which colours its
                            // links by a style sheet rather than linkColor
                            // (so does a family emoji the app's own set lacks)
                            readonly property string drawnBody: Settings.emojiHtml(body, Settings.ownEmoji)
                            readonly property bool code: drawnBody.indexOf("<tt>") >= 0 || drawnBody.length !== body.length
                            text: code ? "<style>a{color:" + del.linkInk + "}</style>" + drawnBody : body
                            textFormat: code ? Text.RichText : Text.StyledText
                            wrapMode: Text.Wrap
                            font: del.jumbo ? Qt.font({family: del.themeFamily, pixelSize: Settings.chatJumboPixelSize})
                                            : del.bodyFont
                            color: del.m.revoked || del.kind === "unsupported" ? del.dimInk : del.ink
                            linkColor: del.linkInk
                            onLinkActivated: link => del.openLink(link)
                            HoverHandler {
                                cursorShape: textLabel.hoveredLink ? Qt.PointingHandCursor : Qt.IBeamCursor
                            }
                        }

                        // link preview card: a wide picture on top when there is one
                        // (videos, posts), else a small square beside the text
                        Loader {
                            active: !del.m.revoked && !!del.preview
                            visible: active
                            Layout.fillWidth: true
                            sourceComponent: Rectangle {
                                id: card
                                readonly property var lp: del.preview
                                readonly property real w: Math.min(Kirigami.Units.gridUnit * 20, del.maxBubble - bubble.padX * 2)
                                readonly property bool big: !!lp.thumbnail_path && lp.thumbnail_width >= 200
                                                            && lp.thumbnail_width >= lp.thumbnail_height * 0.9
                                implicitHeight: cardCol.implicitHeight + Kirigami.Units.smallSpacing * 2
                                implicitWidth: w
                                radius: Kirigami.Units.cornerRadius
                                color: Qt.alpha(del.ink, 0.06)
                                ColumnLayout {
                                    id: cardCol
                                    anchors.fill: parent
                                    anchors.margins: Kirigami.Units.smallSpacing
                                    spacing: Kirigami.Units.smallSpacing
                                    Image {
                                        visible: card.big
                                        source: visible ? Desktop.thumbUrl(card.lp.thumbnail_path) : ""
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: visible
                                            ? Math.min((card.w - Kirigami.Units.smallSpacing * 2) * card.lp.thumbnail_height / card.lp.thumbnail_width,
                                                       Kirigami.Units.gridUnit * 14)
                                            : 0
                                        fillMode: Image.PreserveAspectCrop
                                        asynchronous: true
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Image {
                                            visible: !!card.lp.thumbnail_path && !card.big
                                            source: visible ? Desktop.thumbUrl(card.lp.thumbnail_path) : ""
                                            Layout.preferredWidth: Kirigami.Units.gridUnit * 3
                                            Layout.preferredHeight: Kirigami.Units.gridUnit * 3
                                            fillMode: Image.PreserveAspectCrop
                                            asynchronous: true
                                            sourceSize: Qt.size(Math.ceil(Kirigami.Units.gridUnit * 3 * Screen.devicePixelRatio),
                                                                Math.ceil(Kirigami.Units.gridUnit * 3 * Screen.devicePixelRatio))
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 0
                                            Text {
                                                color: del.ink
                                                text: card.lp.title
                                                font.weight: Font.DemiBold
                                                font.pixelSize: Settings.chatPixelSize
                                                elide: Text.ElideRight
                                                maximumLineCount: 2
                                                wrapMode: Text.Wrap
                                                textFormat: Text.PlainText
                                                Layout.fillWidth: true
                                            }
                                            Text {
                                                text: card.lp.description || card.lp.host
                                                elide: Text.ElideRight
                                                maximumLineCount: 2
                                                wrapMode: Text.Wrap
                                                textFormat: Text.PlainText
                                                font: del.smallFont
                                                color: del.dimInk
                                                Layout.fillWidth: true
                                            }
                                            Text {
                                                visible: !!card.lp.description && !!card.lp.host
                                                text: card.lp.host || ""
                                                elide: Text.ElideRight
                                                textFormat: Text.PlainText
                                                font: del.smallFont
                                                color: del.dimInk
                                                Layout.fillWidth: true
                                            }
                                        }
                                    }
                                }
                                TapHandler { onTapped: Qt.openUrlExternally(card.lp.url) }
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                            }
                        }

                        // time, edited, ticks; under a sticker or a big emoji,
                        // with no bubble, on a dark pill so any wallpaper reads
                        QQC2.Control {
                            id: meta
                            readonly property bool pill: bubble.bare
                            readonly property color dim: pill ? Qt.rgba(1, 1, 1, 0.92) : del.dimInk
                            Layout.alignment: Qt.AlignRight
                            leftPadding: pill ? Kirigami.Units.smallSpacing * 1.5 : 0
                            rightPadding: leftPadding
                            topPadding: pill ? 1 : 0
                            bottomPadding: topPadding
                            background: Rectangle {
                                visible: meta.pill
                                radius: height / 2
                                color: Qt.rgba(0, 0, 0, 0.5)
                            }
                            contentItem: RowLayout {
                                spacing: Kirigami.Units.smallSpacing
                                Text {
                                    visible: del.m.starred
                                    text: "★"
                                    font: del.smallFont
                                    color: del.themeNeutral
                                }
                                Text {
                                    visible: del.m.edited && !del.m.revoked
                                    text: "<i>" + qsTranslate("MessageDelegate", "edited") + "</i>"
                                    textFormat: Text.StyledText
                                    font: del.smallFont
                                    color: meta.dim
                                }
                                Loader {
                                    active: del.linked
                                    visible: active
                                    Layout.preferredWidth: Math.round(Settings.chatSmallPixelSize * 1.6)
                                    Layout.preferredHeight: Layout.preferredWidth
                                    // on white, or the mark would melt into a
                                    // bubble that has its own network's colour
                                    sourceComponent: Rectangle {
                                        radius: height * 0.3
                                        color: "#f7f8fa"
                                        NetworkIcon {
                                            anchors.fill: parent
                                            anchors.margins: Math.max(1, Math.round(parent.height * 0.1))
                                            service: Messenger.serviceOf(del.m.chat_id || "")
                                        }
                                    }
                                }
                                Text {
                                    text: Desktop.formatTime(del.m.t_ms)
                                    font: del.smallFont
                                    color: meta.dim
                                }
                                Text {
                                    visible: del.mine
                                    text: H.statusText(del.m.status)
                                    font: del.smallFont
                                    color: del.m.status === "MESSAGE_STATUS_FAILED" ? del.themeNegative
                                         : H.isRead(del.m.status) ? (meta.pill ? "#8fd3ff" : del.linkInk) : meta.dim
                                    QQC2.ToolTip.visible: failHover.hovered && !!del.m.error
                                    QQC2.ToolTip.text: del.m.error || ""
                                    HoverHandler { id: failHover }
                                }
                            }
                        }
                    }
                }

                ReactionBar {
                    id: reactionBar
                    message: del.m
                    // hung on the bubble's bottom edge, in from its corner
                    Layout.alignment: del.mine ? Qt.AlignRight : Qt.AlignLeft
                    Layout.topMargin: -Kirigami.Units.smallSpacing * 1.5
                    Layout.leftMargin: Kirigami.Units.smallSpacing * 2
                    Layout.rightMargin: Kirigami.Units.smallSpacing * 2
                    z: 5
                }
            }
        }
    }

    // a file: icon, name, size; click opens, or downloads first
    component DocumentBox: QQC2.ItemDelegate {
        id: doc
        required property var message
        property color ink: Kirigami.Theme.textColor
        property color dimInk: Qt.alpha(Kirigami.Theme.textColor, 0.75)
        property font smallFont: Kirigami.Theme.smallFont
        readonly property var media: message.document.media
        implicitWidth: Kirigami.Units.gridUnit * 16
        padding: Kirigami.Units.smallSpacing
        background: Rectangle {
            radius: Kirigami.Units.cornerRadius
            color: Qt.alpha(ink, doc.hovered ? 0.1 : 0.06)
        }
        contentItem: RowLayout {
            Kirigami.Icon {
                source: Desktop.mimeIcon(doc.media.mime || "")
                Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                Layout.preferredHeight: Kirigami.Units.iconSizes.medium
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                QQC2.Label {
                    color: doc.ink
                    text: doc.message.document.filename || qsTranslate("MessageDelegate", "Document")
                    elide: Text.ElideMiddle
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                }
                QQC2.Label {
                    text: {
                        const p = [];
                        if (doc.media.size_bytes > 0) p.push(Desktop.formatSize(doc.media.size_bytes));
                        if (doc.message.document.page_count > 0) p.push(qsTranslate("MessageDelegate", "%n page(s)", "", doc.message.document.page_count));
                        if (doc.media.download_error) p.push(doc.media.download_error);
                        return p.join(" · ");
                    }
                    font: smallFont
                    color: doc.media.download_error ? Kirigami.Theme.negativeTextColor : dimInk
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
            Loader {
                active: !!doc.media.downloading
                visible: active
                Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                sourceComponent: QQC2.BusyIndicator { running: true }
            }
            Kirigami.Icon {
                visible: !doc.media.path && !doc.media.downloading
                source: "download"
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
            }
        }
        onClicked: {
            if (doc.media.path)
                Desktop.openFile(doc.media.path);
            else if (!doc.media.downloading)
                Messenger.call("media_download", {message_id: doc.message.id});
        }
    }

    // a voice note or an audio file, played in place, drawn like Messenger's
    // on every protocol: a round play button, the waveform as rounded bars
    // (filled in up to where it plays, with a knob there), the time and the
    // speed. The bars come from Waveforms (C++): the sender's waveform, or
    // one worked out from the downloaded file. The player is made on the
    // first play: one per bubble on screen would cost a decoder and an audio
    // stream each.
    component AudioBox: RowLayout {
        id: audio
        required property var message
        property color ink: Kirigami.Theme.textColor
        property color dimInk: Qt.alpha(Kirigami.Theme.textColor, 0.75)
        property font smallFont: Kirigami.Theme.smallFont
        readonly property bool isVoice: message.body_case === "voice"
        readonly property var media: isVoice ? message.voice.media : message.audio.media
        property bool wantPlay: false
        property var player: null
        // playback speed, kept while the bubble shows this message
        property real speed: 1
        // a bubble scrolled out is handed another message (ListView
        // reuseItems): what played here belongs to the old one
        readonly property string messageId: message.id || ""
        onMessageIdChanged: {
            wantPlay = false;
            speed = 1;
            if (player) {
                const p = player;
                player = null;
                p.stop();
                p.destroy();
            }
        }
        onSpeedChanged: if (player) player.playbackRate = speed
        readonly property bool playing: player !== null && player.playing
        readonly property real position: player ? player.position : 0
        readonly property real duration: player && player.duration > 0 ? player.duration : (media.duration_ms || 0)
        readonly property real progress: duration > 0 ? Math.min(1, position / duration) : 0
        spacing: Kirigami.Units.largeSpacing
        implicitWidth: Kirigami.Units.gridUnit * 17

        function play() {
            if (!player) {
                const c = Qt.createComponent("AudioPlayer.qml");
                if (c.status !== Component.Ready) {
                    console.warn(c.errorString());
                    return;
                }
                const p = c.createObject(audio, {source: Desktop.fileUrl(media.path), playbackRate: speed});
                p.started.connect(() => {
                    if (audio.isVoice && !audio.message.from_me && !audio.message.voice.played)
                        Messenger.call("message_mark_played", {message_id: audio.message.id});
                });
                // done: give the decoder and the audio stream back
                p.finished.connect(() => Qt.callLater(() => {
                    if (audio.player === p && p.stopped) {
                        audio.player = null;
                        p.destroy();
                    }
                }));
                player = p;
            }
            player.play();
        }

        function toggle() {
            if (audio.playing) {
                audio.player.pause();
            } else if (audio.media.path) {
                audio.play();
            } else if (!audio.media.downloading) {
                audio.wantPlay = true;
                Messenger.call("media_download", {message_id: audio.message.id});
            }
        }

        function seek(fraction) {
            if (player !== null && player.seekable && duration > 0)
                player.position = Math.max(0, Math.min(1, fraction)) * duration;
        }

        onMediaChanged: {
            if (wantPlay && media.path) {
                wantPlay = false;
                play();
            }
        }

        // the round play / pause button
        Item {
            id: playButton
            Layout.preferredWidth: Kirigami.Units.gridUnit * 2.4
            Layout.preferredHeight: Layout.preferredWidth
            Layout.alignment: Qt.AlignVCenter
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: Qt.alpha(audio.ink, playHover.hovered ? 0.22 : 0.14)
            }
            // drawn, not an icon: the same solid shapes in every theme
            Shape {
                id: glyph
                anchors.centerIn: parent
                // the triangle's weight is left of its box: nudged to look centred
                anchors.horizontalCenterOffset: audio.playing ? 0 : width * 0.1
                width: parent.width * 0.36
                height: width
                visible: !audio.media.downloading
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeWidth: 0
                    strokeColor: "transparent"
                    fillColor: audio.ink
                    joinStyle: ShapePath.RoundJoin
                    PathSvg {
                        path: {
                            const w = glyph.width, h = glyph.height;
                            if (audio.playing) {
                                const bar = w * 0.32;
                                return `M 0 0 L ${bar} 0 L ${bar} ${h} L 0 ${h} Z `
                                     + `M ${w - bar} 0 L ${w} 0 L ${w} ${h} L ${w - bar} ${h} Z`;
                            }
                            return `M ${w * 0.08} 0 L ${w} ${h / 2} L ${w * 0.08} ${h} Z`;
                        }
                    }
                }
            }
            QQC2.BusyIndicator {
                anchors.fill: parent
                anchors.margins: Kirigami.Units.smallSpacing
                running: visible
                visible: !!audio.media.downloading
            }
            HoverHandler { id: playHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: audio.toggle() }
            QQC2.ToolTip.text: audio.playing ? qsTr("Pause") : qsTr("Play")
            QQC2.ToolTip.visible: playHover.hovered
            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
        }

        // the waveform: as many bars as fit
        Item {
            id: track
            Layout.fillWidth: true
            Layout.minimumWidth: Kirigami.Units.gridUnit * 6
            Layout.preferredWidth: Kirigami.Units.gridUnit * 11
            Layout.preferredHeight: Kirigami.Units.gridUnit * 2.4
            Layout.alignment: Qt.AlignVCenter
            readonly property int barWidth: Math.max(3, Math.round(Kirigami.Units.gridUnit / 4.5))
            readonly property int gap: Math.max(3, Math.round(barWidth * 1.1))
            readonly property int count: Math.max(8, Math.floor((width + gap) / (barWidth + gap)))
            readonly property var wave: audio.isVoice ? (audio.message.voice.waveform || []) : []
            readonly property var levels: {
                Waveforms.revision; // asked again when a file's bars are ready
                const l = Waveforms.levels(wave, audio.media.path || "", count);
                // none yet (not downloaded): a row of low bars
                return l.length > 0 ? l : Array(count).fill(0.12);
            }
            readonly property bool started: audio.player !== null || audio.position > 0

            Repeater {
                model: track.levels
                delegate: Rectangle {
                    required property real modelData
                    required property int index
                    x: index * (track.barWidth + track.gap)
                    width: track.barWidth
                    height: Math.max(track.barWidth, Math.round(track.height * modelData))
                    anchors.verticalCenter: parent.verticalCenter
                    radius: width / 2
                    color: track.started && (index + 0.5) / track.count <= audio.progress
                           ? audio.ink : Qt.alpha(audio.ink, 0.4)
                }
            }
            // the knob where it plays
            Rectangle {
                visible: track.started
                width: Kirigami.Units.gridUnit * 0.85
                height: width
                radius: width / 2
                color: audio.ink
                anchors.verticalCenter: parent.verticalCenter
                x: Math.max(0, Math.min(track.width - width, audio.progress * track.width - width / 2))
            }
            MouseArea {
                anchors.fill: parent
                enabled: audio.player !== null && audio.player.seekable
                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                onPressed: ev => audio.seek(ev.x / width)
                onPositionChanged: ev => { if (pressed) audio.seek(ev.x / width); }
            }
        }

        // the time (where it plays, or how long it is) and the speed
        ColumnLayout {
            Layout.alignment: Qt.AlignVCenter
            spacing: Kirigami.Units.smallSpacing
            QQC2.Label {
                Layout.alignment: Qt.AlignHCenter
                text: Desktop.formatDuration(track.started ? audio.position : audio.duration)
                color: audio.ink
                font.features: { "tnum": 1 }
            }
            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: speedLabel.implicitWidth + Kirigami.Units.largeSpacing * 2
                implicitHeight: speedLabel.implicitHeight + Kirigami.Units.smallSpacing
                radius: height / 2
                color: Qt.alpha(audio.ink, speedHover.hovered ? 0.22 : 0.14)
                QQC2.Label {
                    id: speedLabel
                    anchors.centerIn: parent
                    text: audio.speed + "x"
                    color: audio.ink
                    font: audio.smallFont
                }
                HoverHandler { id: speedHover; cursorShape: Qt.PointingHandCursor }
                // 1x, 1.5x, 2x, round again
                TapHandler { onTapped: audio.speed = audio.speed >= 2 ? 1 : audio.speed + 0.5 }
                QQC2.ToolTip.text: qsTr("Playback speed")
                QQC2.ToolTip.visible: speedHover.hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
        }
    }
}
