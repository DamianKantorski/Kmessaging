import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import WhatevrKde
import "Helpers.js" as H

// One chat: header, transcript, composer. Lives in a tab of the workspace,
// alone or beside others in a group.
FocusScope {
    id: page

    required property string chatId
    required property bool focused
    property bool inGroup: false
    readonly property var chat: chatView.object
    readonly property bool isGroup: chat.type === "CHAT_TYPE_GROUP" || chat.type === "CHAT_TYPE_COMMUNITY"
    readonly property string typingText: H.typingLine(root.typing[chatId], isGroup)
    property string lastMarked: ""
    property var menuMessage: ({})

    Kirigami.Theme.colorSet: Kirigami.Theme.Window
    Kirigami.Theme.inherit: false

    Rectangle {
        anchors.fill: parent
        z: -1
        color: Kirigami.Theme.backgroundColor
    }

    // a press anywhere in the pane makes it the focused chat of the group,
    // without taking the press away from what's under it
    PointHandler {
        onActiveChanged: if (active && !page.focused) Workspace.focusChat = page.chatId
    }

    // --- views
    View {
        id: chatView
        view: "chat"
        params: ({chat_id: page.chatId})
        // the daemon has no such chat (another account, a deleted chat):
        // close the pane rather than wait on it forever
        onFailed: (code, message) => {
            if (code === "ERROR_CODE_NOT_FOUND")
                Qt.callLater(Workspace.closeChat, page.chatId);
        }
        onObjectChanged: {
            page.markRead();
            // the phone answered: what it sent sits past our window
            if (!page.chat.loading_older && messages.ready && messages.exhausted && list.wantOlder
                    && messages.windowSize < 256)
                messages.extendOlder(Math.min(50, 256 - messages.windowSize));
        }
    }

    View {
        id: messages
        // the live edge; newest first so the list grows upward from the bottom
        view: "messages"
        params: ({chat_id: page.chatId, latest: {}})
        limit: 60
        descending: true
        onAboutToUpdate: list.wasAtNewest = list.newestVisible()
        onUpdated: {
            page.markRead();
            if (viewerLoader.item && viewerLoader.item.message)
                viewerLoader.item.refresh(byId(viewerLoader.item.message.id));
            // a new message or a reaction under the newest: keep the bottom in view
            if (list.wasAtNewest)
                Qt.callLater(list.positionViewAtBeginning);
        }
    }

    // the account itself, for my own picture beside my bubbles
    View {
        id: selfView
        view: "self"
        enabled: Settings.bubbleAvatars === 2
    }
    readonly property var selfRow: selfView.count > 0 ? selfView.get(0) : ({})

    View {
        id: presence
        view: "presence"
        params: ({chat_id: page.chatId})
        enabled: !page.isGroup && page.chatId !== ""
    }

    readonly property string subtitle: {
        if (typingText)
            return typingText;
        if (isGroup)
            return qsTr("Grupa");
        for (let i = 0; i < presence.count; ++i) {
            const p = presence.get(i);
            if (p.person && p.person.self)
                continue;
            if (p.availability === "AVAILABILITY_ONLINE")
                return qsTr("dostępny(a)");
            if (p.last_seen_ms > 0)
                return qsTr("ostatnio: %1 %2").arg(Desktop.formatDay(p.last_seen_ms).toLowerCase()).arg(Desktop.formatTime(p.last_seen_ms));
        }
        return "";
    }

    // --- read receipts: the newest message we actually see
    function markRead() {
        if (!messages.ready || messages.count === 0 || !root.active || !root.visible || !page.visible)
            return;
        if (!(chat.unread > 0 || chat.marked_unread))
            return;
        const newest = messages.get(0);
        if (!newest.id || newest.id === lastMarked)
            return;
        lastMarked = newest.id;
        Client.call("chat_mark_read", {chat_id: chatId, up_to_message_id: newest.id});
    }

    Connections {
        target: root
        function onActiveChanged() { page.lastMarked = ""; page.markRead(); }
    }

    // --- older history: the local store first, then the phone
    function loadOlder() {
        if (!messages.ready || messages.extending)
            return;
        const cap = 256;
        if (!messages.exhausted && messages.windowSize < cap) {
            messages.extendOlder(Math.min(50, cap - messages.windowSize));
        } else if (messages.exhausted && !chat.history_exhausted && !chat.loading_older) {
            Client.call("chat_request_older", {chat_id: chatId});
        }
    }

    // --- typing: composing while keys come, paused after five quiet seconds
    property bool composing: false
    Timer {
        id: typingTimer
        interval: 5000
        onTriggered: page.setComposing(false)
    }
    function setComposing(on) {
        if (composing === on)
            return;
        composing = on;
        Client.call("chat_typing", {chat_id: chatId, composing: on});
    }
    Component.onDestruction: if (composing) Client.call("chat_typing", {chat_id: chatId, composing: false})

    function send(text) {
        if (composer.editing) {
            const id = composer.editing.id;
            if (text && text !== composer.editing.text)
                Client.call("message_edit", {message_id: id, text: text}, (res, err) => {
                    if (err && err.code === "ERROR_CODE_EXPIRED")
                        root.showError(qsTr("Tej wiadomości nie można już edytować"));
                });
            composer.clearAll();
            return;
        }
        const replyTo = composer.replyTo ? composer.replyTo.id : "";
        if (composer.attachments.length > 0) {
            composer.attachments.forEach((path, i) => {
                Client.call("send_media", {
                    chat_id: chatId,
                    path: path,
                    caption: i === 0 ? text : "",
                    reply_to: i === 0 ? replyTo : "",
                    as_document: composer.asDocument,
                    key: Client.newKey()
                });
            });
        } else {
            Client.call("send_text", {chat_id: chatId, text: text, reply_to: replyTo, key: Client.newKey()});
        }
        setComposing(false);
        typingTimer.stop();
        composer.clearAll();
        list.positionViewAtBeginning();
    }

    // the newest message of ours that can still be edited (arrow up)
    function editLast() {
        const now = Desktop.now();
        for (let i = 0; i < Math.min(messages.count, 30); ++i) {
            const m = messages.get(i);
            if (H.canEdit(m, now)) {
                composer.startEdit(m);
                return;
            }
        }
    }

    // the viewer (and its player) exist only while something is shown
    Loader {
        id: viewerLoader
        active: false
        sourceComponent: MediaViewer {
            onClosed: Qt.callLater(() => viewerLoader.active = false)
        }
    }
    function showMedia(message) {
        viewerLoader.active = true;
        viewerLoader.item.show(message);
    }

    // --- the message menu
    QQC2.Menu {
        id: messageMenu
        readonly property var m: page.menuMessage
        readonly property var media: H.mediaOf(m || {}) || ({})

        QQC2.MenuItem {
            // quick reactions in one row
            contentItem: RowLayout {
                spacing: 0
                Repeater {
                    model: H.quickReactions
                    delegate: QQC2.ToolButton {
                        required property string modelData
                        text: modelData
                        onClicked: {
                            const mine = (messageMenu.m.reaction_counts || []).some(r => r.mine && r.emoji === modelData);
                            Client.call("message_react", {message_id: messageMenu.m.id, emoji: mine ? "" : modelData});
                            messageMenu.close();
                        }
                    }
                }
                QQC2.ToolButton {
                    icon.name: "list-add"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Inna reakcja…")
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: {
                        messageMenu.close();
                        reactionPicker.open();
                    }
                }
            }
            background: Item {}
            enabled: !messageMenu.m.revoked
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: qsTr("Odpowiedz")
            icon.name: "mail-reply-sender"
            enabled: !messageMenu.m.revoked && !page.chat.read_only
            onTriggered: { composer.replyTo = messageMenu.m; composer.editing = null; composer.focusInput(); }
        }
        QQC2.MenuItem {
            text: qsTr("Edytuj")
            icon.name: "document-edit"
            visible: H.canEdit(messageMenu.m, Desktop.now())
            height: visible ? implicitHeight : 0
            onTriggered: composer.startEdit(messageMenu.m)
        }
        QQC2.MenuItem {
            text: qsTr("Kopiuj tekst")
            icon.name: "edit-copy"
            visible: !!messageMenu.m.text
            height: visible ? implicitHeight : 0
            onTriggered: Desktop.copyText(messageMenu.m.text)
        }
        QQC2.MenuItem {
            text: qsTr("Pobierz")
            icon.name: "download"
            visible: !!H.mediaOf(messageMenu.m || {}) && !messageMenu.media.path && !messageMenu.media.downloading
            height: visible ? implicitHeight : 0
            onTriggered: Client.call("media_download", {message_id: messageMenu.m.id})
        }
        QQC2.MenuItem {
            text: qsTr("Zapisz jako…")
            icon.name: "document-save-as"
            visible: !!messageMenu.media.path
            height: visible ? implicitHeight : 0
            onTriggered: {
                saveDialog.path = messageMenu.media.path;
                saveDialog.currentFile = "file:///" + messageMenu.media.path.split("/").pop();
                saveDialog.open();
            }
        }
        QQC2.MenuItem {
            text: qsTr("Pokaż w folderze")
            icon.name: "folder-open"
            visible: !!messageMenu.media.path
            height: visible ? implicitHeight : 0
            onTriggered: Desktop.showInFolder(messageMenu.media.path)
        }
        QQC2.MenuItem {
            text: messageMenu.m.starred ? qsTr("Usuń gwiazdkę") : qsTr("Oznacz gwiazdką")
            icon.name: "starred-symbolic"
            onTriggered: Client.call("message_star", {message_id: messageMenu.m.id, starred: !messageMenu.m.starred})
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: qsTr("Usuń u mnie")
            icon.name: "edit-delete"
            onTriggered: Client.call("message_delete", {message_id: messageMenu.m.id})
        }
        QQC2.MenuItem {
            text: qsTr("Usuń dla wszystkich")
            icon.name: "edit-delete-remove"
            visible: !!messageMenu.m.from_me && !messageMenu.m.revoked
            height: visible ? implicitHeight : 0
            onTriggered: deleteDialog.open()
        }
    }

    // any emoji as a reaction, from the menu's "+"
    EmojiPicker {
        id: reactionPicker
        closeOnPick: true
        x: (page.width - width) / 2
        y: (page.height - height) / 2
        onPicked: e => Client.call("message_react", {message_id: page.menuMessage.id, emoji: e})
    }

    Kirigami.PromptDialog {
        id: deleteDialog
        title: qsTr("Usunąć dla wszystkich?")
        subtitle: qsTr("Wiadomość zniknie u wszystkich uczestników czatu.")
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onAccepted: Client.call("message_revoke", {message_id: page.menuMessage.id}, (res, err) => {
            if (err && err.code === "ERROR_CODE_EXPIRED")
                root.showError(qsTr("Na usunięcie dla wszystkich jest już za późno"));
        })
    }

    FileDialog {
        id: saveDialog
        property string path
        fileMode: FileDialog.SaveFile
        onAccepted: if (!Desktop.saveCopy(path, selectedFile)) root.showError(qsTr("Nie udało się zapisać pliku"))
    }

    // --- layout
    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // header: who, what they're doing, and the pane's own actions
        QQC2.ToolBar {
            Layout.fillWidth: true
            position: QQC2.ToolBar.Header
            contentItem: RowLayout {
                spacing: Kirigami.Units.largeSpacing
                Avatar {
                    path: page.chat.avatar_path || ""
                    name: page.chat.name || ""
                    group: page.isGroup
                    Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                    Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                    Layout.leftMargin: Kirigami.Units.smallSpacing
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Kirigami.Heading {
                        level: 4
                        text: page.chat.name || ""
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                    }
                    QQC2.Label {
                        visible: text.length > 0
                        text: page.subtitle
                        font: Kirigami.Theme.smallFont
                        color: page.typingText ? Kirigami.Theme.positiveTextColor : Kirigami.Theme.disabledTextColor
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
                QQC2.ToolButton {
                    visible: page.inGroup
                    icon.name: "window-new"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Otwórz w osobnej karcie")
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: Workspace.detachChat(page.chatId)
                }
                QQC2.ToolButton {
                    icon.name: "overflow-menu"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Czat")
                    onClicked: chatMenu.popup()
                    QQC2.Menu {
                        id: chatMenu
                        QQC2.MenuItem {
                            text: page.chat.muted ? qsTr("Włącz powiadomienia") : qsTr("Wycisz")
                            icon.name: page.chat.muted ? "notifications" : "notifications-disabled"
                            onTriggered: Client.call("chat_mute", {chat_id: page.chatId, muted: !page.chat.muted, duration_ms: 0})
                        }
                        QQC2.MenuItem {
                            text: page.chat.pinned ? qsTr("Odepnij") : qsTr("Przypnij")
                            icon.name: "pin"
                            onTriggered: Client.call("chat_pin", {chat_id: page.chatId, pinned: !page.chat.pinned})
                        }
                        QQC2.MenuItem {
                            text: page.chat.archived ? qsTr("Przywróć z archiwum") : qsTr("Archiwizuj")
                            icon.name: "archive-insert"
                            onTriggered: Client.call("chat_archive", {chat_id: page.chatId, archived: !page.chat.archived})
                        }
                        QQC2.MenuSeparator {}
                        QQC2.MenuItem {
                            visible: page.inGroup
                            height: visible ? implicitHeight : 0
                            text: qsTr("Otwórz w osobnej karcie")
                            icon.name: "window-new"
                            onTriggered: Workspace.detachChat(page.chatId)
                        }
                        QQC2.MenuItem {
                            text: page.inGroup ? qsTr("Zamknij ten czat") : qsTr("Zamknij kartę")
                            icon.name: "tab-close"
                            onTriggered: Workspace.closeChat(page.chatId)
                        }
                    }
                }
                QQC2.ToolButton {
                    visible: page.inGroup
                    icon.name: "tab-close"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Zamknij ten czat")
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: Workspace.closeChat(page.chatId)
                }
            }
        }

        // the transcript over the chosen wallpaper
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            Image {
                // tiles are drawn at the screen's real pixels (1:1 even on a
                // 150-200% display); a photo is just cropped to the pane
                readonly property real k: Settings.backgroundTiled ? Screen.devicePixelRatio : 1
                width: parent.width * k
                height: parent.height * k
                scale: 1 / k
                transformOrigin: Item.TopLeft
                visible: Settings.backgroundSource.toString() !== ""
                source: Settings.backgroundSource
                fillMode: Settings.backgroundTiled ? Image.Tile : Image.PreserveAspectCrop
                // a tile at its own size (an own huge one capped at 2048 px);
                // a filling photo decoded at the pane's size, not its own
                sourceSize.width: Settings.backgroundTiled
                    ? Settings.tileDecodeWidth
                    : Math.ceil(Math.max(width, height) * Screen.devicePixelRatio)
                opacity: Settings.backgroundOpacity
                asynchronous: true
                cache: true
            }

            QQC2.ScrollView {
                anchors.fill: parent

                ListView {
                    id: list
                    // panes sit next to each other: nothing may spill out
                    clip: true
                    property bool wantOlder: false
                    property bool wasAtNewest: true
                    // is the newest message (row 0, at the bottom) on screen?
                    function newestVisible() {
                        if (count === 0)
                            return true;
                        const it = itemAtIndex(0);
                        return !!it && it.y < contentY + height && it.y + it.height > contentY;
                    }
                    model: messages
                    verticalLayoutDirection: ListView.BottomToTop
                    spacing: 0
                    topMargin: Kirigami.Units.largeSpacing
                    bottomMargin: Kirigami.Units.largeSpacing
                    cacheBuffer: height * 2
                    boundsBehavior: Flickable.StopAtBounds

                    delegate: MessageDelegate {
                        required property var model
                        width: ListView.view.width
                        isGroup: page.isGroup
                        peerAvatar: page.isGroup ? "" : (page.chat.avatar_path || "")
                        selfAvatar: page.selfRow.avatar_path || ""
                        selfName: page.selfRow.push_name || ""
                        // older is the next row down the model (descending)
                        older: index + 1 < messages.count ? messages.get(index + 1) : ({})
                        onContextMenuRequested: (message, at) => {
                            page.menuMessage = message;
                            messageMenu.popup();
                        }
                        onOpenMedia: message => page.showMedia(message)
                        onReplyRequested: message => {
                            composer.replyTo = message;
                            composer.editing = null;
                            composer.focusInput();
                        }
                        Component.onCompleted: {
                            if (index >= messages.count - 5) {
                                list.wantOlder = true;
                                page.loadOlder();
                            }
                        }
                    }

                    header: Item {
                        // BottomToTop: the header sits at the bottom, under the newest
                        width: ListView.view.width
                        height: page.typingText ? typingBubble.height + Kirigami.Units.smallSpacing : 0
                        Rectangle {
                            id: typingBubble
                            visible: !!page.typingText
                            x: Kirigami.Units.largeSpacing
                            radius: Kirigami.Units.cornerRadius * 2
                            color: Kirigami.Theme.alternateBackgroundColor
                            width: typingLabel.implicitWidth + Kirigami.Units.largeSpacing * 2
                            height: typingLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
                            QQC2.Label {
                                id: typingLabel
                                anchors.centerIn: parent
                                text: page.typingText
                                font.italic: true
                                color: Kirigami.Theme.positiveTextColor
                            }
                        }
                    }

                    footer: Item {
                        // BottomToTop: the footer is above the oldest message
                        width: ListView.view.width
                        height: footerCol.implicitHeight + Kirigami.Units.largeSpacing
                        ColumnLayout {
                            id: footerCol
                            anchors.horizontalCenter: parent.horizontalCenter
                            QQC2.BusyIndicator {
                                Layout.alignment: Qt.AlignHCenter
                                visible: !messages.ready || !!page.chat.loading_older
                                running: visible
                            }
                            QQC2.Button {
                                Layout.alignment: Qt.AlignHCenter
                                visible: messages.ready && messages.windowSize >= 256 && !messages.exhausted
                                text: qsTr("Starsze wiadomości znajdziesz przez wyszukiwanie")
                                flat: true
                                enabled: false
                            }
                            QQC2.Button {
                                Layout.alignment: Qt.AlignHCenter
                                visible: messages.ready && messages.exhausted && !page.chat.history_exhausted
                                         && !page.chat.loading_older
                                text: qsTr("Wczytaj starsze z telefonu")
                                icon.name: "view-history"
                                onClicked: Client.call("chat_request_older", {chat_id: page.chatId})
                            }
                        }
                    }

                    Kirigami.PlaceholderMessage {
                        anchors.centerIn: parent
                        visible: messages.ready && messages.count === 0
                        text: qsTr("Brak wiadomości")
                        icon.name: "dialog-messages"
                    }
                }
            }
        }

        Composer {
            id: composer
            Layout.fillWidth: true
            Component.onCompleted: text = Workspace.draft(page.chatId)
            onTextChanged: Workspace.setDraft(page.chatId, text)
            readOnly: !!page.chat.read_only
            onSubmitted: text => page.send(text)
            onEdited: page.editLast()
            onTyped: {
                page.setComposing(true);
                typingTimer.restart();
            }
        }
    }

    // back to the newest
    QQC2.RoundButton {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Kirigami.Units.gridUnit
        anchors.bottomMargin: composer.height + Kirigami.Units.gridUnit
        visible: list.contentHeight > list.height && list.indexAt(list.width / 2, list.contentY + list.height - Kirigami.Units.gridUnit) > 3
        icon.name: "go-down"
        onClicked: list.positionViewAtBeginning()
        z: 10
    }

    // drop files anywhere on the chat to attach them
    DropArea {
        anchors.fill: parent
        enabled: !page.chat.read_only
        onEntered: drag => drag.accepted = drag.hasUrls
        onDropped: drop => {
            if (drop.hasUrls)
                composer.addFiles(drop.urls.map(u => Desktop.localPath(u)));
        }
        Rectangle {
            anchors.fill: parent
            visible: parent.containsDrag
            color: Qt.alpha(Kirigami.Theme.highlightColor, 0.2)
            border.color: Kirigami.Theme.highlightColor
            border.width: 2
            Kirigami.Heading {
                anchors.centerIn: parent
                text: qsTr("Upuść, aby załączyć")
            }
        }
    }

    function focusComposer() { composer.focusInput() }
    Component.onCompleted: if (focused) Qt.callLater(composer.focusInput)
    onFocusedChanged: if (focused) composer.focusInput()

    // the focused pane of a group wears a frame
    Rectangle {
        anchors.fill: parent
        z: 100
        visible: page.inGroup && page.focused
        color: "transparent"
        border.color: Kirigami.Theme.highlightColor
        border.width: 2
    }
}
