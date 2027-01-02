import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging
import "Helpers.js" as H

// One chat: header, transcript, composer. Lives in a tab of the workspace,
// alone or beside others in a group.
FocusScope {
    id: page

    required property string chatId
    // a network through kmessaging-bridged (WhatsApp, Messenger, ...)
    readonly property bool bridged: Bridges.client(Messenger.serviceOf(chatId)) !== null
    // chats of several networks as one (LinkedChats): each message is its own
    // network's, and an answer goes to the one chosen, or to the one of the
    // message it answers
    readonly property bool linked: Messenger.serviceOf(chatId) === "linked"
    readonly property var linkedGroup: linked && LinkedChats.groups.find(g => g.id === chatId) || ({})
    readonly property string sendTo: !linked ? chatId
        : composer.replyTo && composer.replyTo.chat_id ? composer.replyTo.chat_id : (linkedGroup.target || "")
    readonly property bool blocked: !!chat.blocked
    readonly property bool readOnly: blocked || (linked ? sendTo === "" : !!chat.read_only)
    // what the network of this chat (of the message the menu is for) can do
    // beyond the common things ("star", ...)
    function canDo(feature) {
        return Messenger.can(Messenger.serviceOf(linked ? (menuMessage.id || "") : chatId), feature);
    }
    required property bool focused
    property bool inGroup: false
    // it has its messages
    readonly property bool ready: rows.ready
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
            if (!page.chat.loading_older && rows.ready && rows.exhausted && list.wantOlder
                    && rows.windowSize < page.cap)
                rows.extendOlder(Math.min(50, page.cap - rows.windowSize));
        }
    }

    View {
        id: rows
        // the live edge; newest first so the list grows upward from the bottom
        view: "messages"
        params: ({chat_id: page.chatId, latest: {}})
        limit: 60
        descending: true
        onAboutToUpdate: list.wasAtNewest = list.atNewestEdge()
        onUpdated: {
            page.markRead();
            if (page.pendingJump)
                Qt.callLater(page.tryJump);
            if (viewerLoader.item && viewerLoader.item.message)
                viewerLoader.item.refresh(messages.byId(viewerLoader.item.message.id));
            // a new message or a reaction under the newest: keep the bottom in view
            if (list.wasAtNewest)
                Qt.callLater(list.positionViewAtBeginning);
            fillTimer.restart();
        }
    }

    // what the list shows: the rows, with photos sent together as one album
    MessageGroups {
        id: messages
        source: rows
        service: Messenger.serviceOf(page.chatId)
        hideDeleted: Settings.hideDeleted
    }

    // the account itself, for my own picture beside my bubbles
    View {
        id: selfView
        service: Messenger.serviceOf(page.sendTo || page.chatId)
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
            return qsTr("Group");
        for (let i = 0; i < presence.count; ++i) {
            const p = presence.get(i);
            if (p.person && p.person.self)
                continue;
            if (p.availability === "AVAILABILITY_ONLINE")
                return qsTr("online");
            if (p.last_seen_ms > 0)
                return qsTr("last seen %1 %2").arg(Desktop.formatDay(p.last_seen_ms).toLowerCase()).arg(Desktop.formatTime(p.last_seen_ms));
        }
        return linked ? (linkedGroup.members || []).map(m => displayOf(m.service)).join(" · ") : "";
    }
    function displayOf(service) {
        const b = Bridges.client(service);
        return b ? b.display : service === "telegram" ? "Telegram" : "Session";
    }

    // --- read receipts: the newest message we actually see
    // once the list has laid out what came
    Timer {
        id: fillTimer
        interval: 50
        onTriggered: page.fillUp()
    }

    function markRead() {
        if (!rows.ready || messages.count === 0 || !root.inFront || !root.visible || !page.visible)
            return;
        if (!(chat.unread > 0 || chat.marked_unread))
            return;
        const newest = H.newestStored(messages);
        if (!newest || newest.id === lastMarked)
            return;
        lastMarked = newest.id;
        Messenger.call("chat_mark_read", {chat_id: chatId, up_to_message_id: newest.id});
    }

    Connections {
        target: root
        function onInFrontChanged() { page.lastMarked = ""; page.markRead(); }
    }

    // --- older history: the local store first, then the phone
    // as many bubbles as the list should hold; photos folded into an album
    // are not bubbles
    // (everything is kept in the app: a few thousand is only what a list can
    // hold and still be quick)
    readonly property int cap: linked ? 6000 : 3000
    // the oldest bubble is in sight, or nearly: more, until it no longer is.
    // Sixty photos may be a single album, itself only a part of one
    function fillUp() {
        if (rows.ready && !rows.extending && !rows.exhausted && messages.count > 0
                && list.itemAtIndex(messages.count - 1) !== null)
            loadOlder();
        else if (rows.ready && rows.exhausted && list.atOldestEdge() && list.contentHeight > list.height)
            loadOlder(); // someone waits at the top: on to the network
    }
    function loadOlder() {
        if (!rows.ready || rows.extending)
            return;
        if (!rows.exhausted && rows.windowSize < cap) {
            rows.extendOlder(Math.min(50, cap - rows.windowSize));
        } else if (rows.exhausted && !chat.history_exhausted && !chat.loading_older) {
            Messenger.call("chat_request_older", {chat_id: chatId});
        }
    }

    // --- going to a message (a search hit): scrolled to and flashed; older
    // history is loaded until it turns up, as far as the window can go
    property string flashId: ""
    property string pendingJump: ""
    property int jumpTries: 0
    Timer {
        id: flashTimer
        interval: 1600
        onTriggered: page.flashId = ""
    }
    function jumpTo(id) {
        pendingJump = id;
        jumpTries = 0;
        tryJump();
    }
    function tryJump() {
        if (!pendingJump)
            return;
        const i = messages.indexOf(pendingJump);
        if (i >= 0) {
            list.positionViewAtIndex(i, ListView.Center);
            flashId = pendingJump;
            flashTimer.restart();
            pendingJump = "";
            return;
        }
        if (rows.indexOf(pendingJump) >= 0) {
            // loaded, but not shown (Settings.hideDeleted)
            pendingJump = "";
            root.showError(qsTr("This message was deleted"));
        } else if (jumpTries++ < 60 && !rows.exhausted && rows.windowSize < cap) {
            if (!rows.extending)
                rows.extendOlder(100);
        } else {
            pendingJump = "";
            root.showError(qsTr("This message is too far back in the history to show here"));
        }
    }

    // --- search in this chat: the hits newest first, stepped through with
    // the arrows (or Enter / Shift+Enter)
    property bool searching: false
    property var hits: []
    property int hitIndex: -1
    property bool hitsMore: false
    property bool hitsLoading: false
    function openSearch() {
        searching = true;
        Qt.callLater(() => searchField.forceActiveFocus());
    }
    function closeSearch() {
        searching = false;
        hits = [];
        hitIndex = -1;
        searchField.text = "";
        composer.focusInput();
    }
    function runSearch(more) {
        const q = searchField.typed.trim();
        if (!q) {
            hits = [];
            hitIndex = -1;
            return;
        }
        hitsLoading = true;
        const before = more && hits.length ? hits[hits.length - 1].id : "";
        Messenger.call("search_messages", {chat_id: chatId, query: q, limit: 50, before: before}, (res, err) => {
            hitsLoading = false;
            if (q !== searchField.typed.trim())
                return;
            if (err) {
                root.showError(err.message);
                return;
            }
            const found = res.messages || [];
            hits = more ? hits.concat(found) : found;
            hitsMore = !!res.more;
            if (!more && hits.length) {
                hitIndex = 0;
                jumpTo(hits[0].id);
            } else if (!more) {
                hitIndex = -1;
            }
        });
    }
    // older: further back (the hits are newest first)
    function stepHit(older) {
        if (!hits.length)
            return;
        const next = hitIndex + (older ? 1 : -1);
        if (next >= hits.length) {
            if (hitsMore && !hitsLoading)
                runSearch(true);
            return;
        }
        if (next < 0)
            return;
        hitIndex = next;
        jumpTo(hits[next].id);
    }
    Timer {
        id: searchDelay
        interval: 350
        onTriggered: page.runSearch(false)
    }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: page.focused
        onActivated: page.openSearch()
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
        if (sendTo)
            Messenger.call("chat_typing", {chat_id: sendTo, composing: on});
    }
    Component.onDestruction: if (composing && sendTo) Messenger.call("chat_typing", {chat_id: sendTo, composing: false})

    function send(text) {
        if (composer.editing) {
            const id = composer.editing.id;
            if (text && text !== composer.editing.text)
                Messenger.call("message_edit", {message_id: id, text: text}, (res, err) => {
                    if (err && err.code === "ERROR_CODE_EXPIRED")
                        root.showError(qsTr("This message can no longer be edited"));
                });
            composer.clearAll();
            return;
        }
        const replyTo = composer.replyTo ? composer.replyTo.id : "";
        if (composer.attachments.length > 0 && composer.asLink) {
            FileLinks.send(sendTo, composer.attachments, text, replyTo, Settings.linkLock,
                           composer.linkPassword.trim() || FileLinks.newPassword(), Settings.linkLevel,
                           {tellPassword: Settings.linkTellPassword, reuse: Settings.linkReuse,
                            ownPassword: composer.linkPasswordOwn && composer.linkPassword.trim() !== ""});
        } else if (composer.refused.length > 0) {
            // (it would only fail; they stay, to be sent as a link or taken out)
            root.showError(qsTr("%1 does not take files of this kind").arg(composer.displayOf(Messenger.serviceOf(sendTo))));
            return;
        } else if (composer.tooLarge.length > 0) {
            // (the same: the line over the field says what can be done)
            root.showError(composer.largeSaid());
            return;
        } else if (composer.attachments.length > 0) {
            // prepared to the chosen quality, then sent in order (Outbox, C++)
            Outbox.send(sendTo, composer.attachments, text, replyTo, composer.asDocument, composer.quality, Settings.groupMedia);
        } else {
            Messenger.call("send_text", {chat_id: sendTo, text: text, reply_to: replyTo, key: Messenger.newKey()});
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
    // items: what the arrows step through -- an album's own photos when it
    // was opened from one; else the chat's photos and videos
    function showMedia(message, items) {
        viewerLoader.active = true;
        viewerLoader.item.lookup = id => messages.byId(id);
        viewerLoader.item.show(message, items || messages.media());
    }

    // messages that did not go out, once more (oldest first)
    function sendAgain(ids) {
        // each chat's by themselves: linked ones have several
        const byChat = {};
        for (const id of ids) {
            const c = messages.byId(id).chat_id || chatId;
            byChat[c] = (byChat[c] || []).concat([id]);
        }
        for (const c in byChat)
            Messenger.call("send_retry", {message_id: byChat[c][0], message_ids: byChat[c]}, (res, err) => {
                if (err)
                    root.showError(qsTr("Could not send again: %1").arg(err.message));
            });
    }

    // deleted, here ("message_delete") or for everyone ("message_revoke"). A
    // bubble that goes with all it stands for falls to dust
    function deleteMessages(ids, method) {
        const row = messages.indexOf(ids[0]);
        const entry = messages.get(row);
        const bubble = H.idsOf(entry).length === ids.length ? list.itemAtIndex(row) : null;
        if (bubble && bubble.canCrumble) {
            messages.hold(entry.id);
            bubble.crumble();
        }
        let told = false;
        for (const id of ids)
            Messenger.call(method, {message_id: id}, (res, err) => {
                // (said once for all of an album)
                if (!err || told)
                    return;
                told = true;
                messages.release(entry.id, true);
                root.showError(err.code === "ERROR_CODE_EXPIRED" ? qsTr("It is too late to delete this for everyone")
                                                                 : qsTr("Could not delete the message: %1").arg(err.message));
            });
    }

    // messages on their way, or that never went, taken back
    function takeBack(ids) {
        for (const id of ids)
            Messenger.call("send_cancel", {message_id: id}, (res, err) => {
                if (err && err.code === "ERROR_CODE_REJECTED")
                    root.showError(qsTr("The message has already gone out"));
                else if (err)
                    root.showError(qsTr("Could not cancel the send: %1").arg(err.message));
            });
    }

    // a photo to the clipboard; one not fetched yet, as soon as it is here
    property string copyWhenHere: ""
    function copyImage(message) {
        const media = H.mediaOf(message) || {};
        if (media.path) {
            copyWhenHere = "";
            if (!Desktop.copyImage(media.path))
                root.showError(qsTr("This picture can't be copied"));
            return;
        }
        copyWhenHere = message.id;
        copyWait.left = 100;
        Messenger.call("media_download", {message_id: message.id}, (res, err) => {
            if (err) {
                copyWhenHere = "";
                root.showError(qsTr("The picture could not be fetched: %1").arg(err.message));
            }
        });
    }
    Timer {
        id: copyWait
        property int left: 0
        interval: 300
        repeat: true
        running: page.copyWhenHere !== ""
        onTriggered: {
            const m = messages.byId(page.copyWhenHere);
            if (m && m.id && (H.mediaOf(m) || {}).path)
                page.copyImage(m);
            else if (--left <= 0)
                page.copyWhenHere = "";
        }
    }

    // all the photos and videos of an album to keep: a folder is asked for
    // (on a phone they go to its gallery), what is not here yet is fetched
    function albumOf(message) {
        const entry = message && message.id ? messages.get(messages.indexOf(message.id)) : null;
        return entry && entry.body_case === "album" && entry.album ? entry.album.items : [];
    }
    function saveAlbum(message) {
        albumSave.ids = albumOf(message).map(i => i.id);
        if (Qt.platform.os === "android")
            albumSave.begin("");
        else
            albumFolder.open();
    }
    FolderDialog {
        id: albumFolder
        currentFolder: Desktop.saveFolder()
        onAccepted: albumSave.begin(selectedFolder)
    }
    Timer {
        id: albumSave
        property var ids: []
        property url folder
        // rounds without a file having come
        property int idle: 0
        property int here: 0
        property bool saving: false
        interval: 300
        repeat: true
        function files() {
            return ids.map(id => (H.mediaOf(messages.byId(id)) || {}));
        }
        function begin(where) {
            if (ids.length === 0 || running || saving)
                return;
            folder = where;
            idle = here = 0;
            files().forEach((f, i) => { if (!f.path && !f.downloading) Messenger.call("media_download", {message_id: ids[i]}); });
            if (files().some(f => !f.path))
                root.showPassiveNotification(qsTr("Fetching the album…"));
            start();
        }
        onTriggered: {
            const all = files(), ready = all.filter(f => f.path);
            idle = ready.length > here || all.some(f => f.downloading) ? 0 : idle + 1;
            here = ready.length;
            // (what does not come within half a minute is said to be missing)
            if (ready.length < all.length && idle < 100 && !all.every(f => f.path || f.download_error))
                return;
            stop();
            if (ready.length === 0) {
                root.showError(qsTr("The album could not be saved"));
                return;
            }
            saving = true;
            Desktop.saveAll(ready.map(f => f.path), folder);
        }
    }
    Connections {
        target: Desktop
        enabled: albumSave.saving
        function onSavedAll(saved, failed) {
            const missing = albumSave.ids.length - saved;
            albumSave.saving = false;
            if (saved === 0)
                root.showError(qsTr("The album could not be saved"));
            else if (missing > 0)
                root.showError(qsTr("Saved %1 of %2 files").arg(saved).arg(albumSave.ids.length));
            else
                root.showPassiveNotification(Qt.platform.os === "android" ? qsTr("Saved in the gallery, album Kmessaging: %n file(s)", "", saved)
                                                                          : qsTr("Saved: %n file(s)", "", saved));
        }
    }

    // --- the message menu
    // an entry with a larger icon, to go with the reactions above: the style
    // draws a menu's at 16 px whatever is asked
    component MessageMenuItem: QQC2.MenuItem {
        id: entry
        contentItem: RowLayout {
            spacing: Kirigami.Units.smallSpacing * 1.5
            Item {
                Layout.leftMargin: Kirigami.Units.smallSpacing * 1.5
                Layout.preferredWidth: Math.round(Kirigami.Units.iconSizes.small * 1.4)
                Layout.preferredHeight: Layout.preferredWidth
                Kirigami.Icon {
                    anchors.centerIn: parent
                    // (the star has no air around it, as the others do)
                    width: entry.icon.name === "starred-symbolic" ? Kirigami.Units.iconSizes.small : parent.width
                    height: width
                    source: entry.icon.name
                    color: entry.icon.color
                    selected: entry.pressed
                }
            }
            QQC2.Label {
                Layout.fillWidth: true
                Layout.rightMargin: Kirigami.Units.smallSpacing * 1.5
                // (only the desktop style underlines letters)
                text: entry.Kirigami.MnemonicData.richTextLabel || entry.text
                font: entry.font
                color: entry.pressed ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                elide: Text.ElideRight
            }
        }
    }
    // On a phone made before it is asked for, in a quiet moment after the chat
    // is there: under a held finger its making was a part of the wait
    Timer {
        interval: 700
        repeat: true
        running: Desktop.phone && page.visible && page.focused && messages.count > 0 && !messageMenuHolder.item
        onTriggered: {
            if (list.moving || !messages.get(0).id)
                return;
            page.menuMessage = messages.get(0);
            messageMenuHolder.need();
        }
    }
    OnDemand {
        id: messageMenuHolder
        what: ScaledMenu {
            id: messageMenu
            readonly property var m: page.menuMessage
            readonly property var media: H.mediaOf(m || {}) || ({})
            // how many messages one bubble stands for (an album's)
            readonly property int stands: H.idsOf(m || {id: ""}).length
            // ours and not gone out (yet or ever): sent again or taken back
            readonly property bool unsent: !!m && !!m.from_me
                && (m.status === "MESSAGE_STATUS_PENDING" || m.status === "MESSAGE_STATUS_FAILED")

            // what failed of this message (of an album: its files that did)
            readonly property var failedIds: H.idsOf(m || {id: ""}).filter(id => messages.failedIds.indexOf(id) >= 0)

            MessageMenuItem {
                text: qsTr("Send again")
                icon.name: "view-refresh"
                visible: messageMenu.failedIds.length > 0
                height: visible ? implicitHeight : 0
                onTriggered: page.sendAgain(messageMenu.failedIds)
            }
            QQC2.MenuItem {
                // quick reactions in one row, as large as the menu's width lets them
                leftPadding: Kirigami.Units.smallSpacing
                rightPadding: Kirigami.Units.smallSpacing
                contentItem: RowLayout {
                    id: reactionRow
                    readonly property int cell: Math.round(Kirigami.Units.gridUnit * 2)
                    spacing: 0
                    Repeater {
                        model: H.quickReactions
                        delegate: QQC2.ToolButton {
                            required property string modelData
                            Accessible.name: modelData
                            Layout.fillWidth: true
                            Layout.preferredWidth: reactionRow.cell
                            Layout.preferredHeight: reactionRow.cell
                            padding: 0
                            // (the style draws a button's own text at the menu's size)
                            contentItem: Text {
                                text: modelData
                                font.family: Settings.ownEmoji ? Settings.emojiFamily(text, true) : Application.font.family
                                font.pixelSize: Math.round(reactionRow.cell * 0.72)
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            onClicked: {
                                const mine = (messageMenu.m.reaction_counts || []).some(r => r.mine && r.emoji === modelData);
                                Messenger.call("message_react", {message_id: messageMenu.m.id, emoji: mine ? "" : modelData, toggle: modelData});
                                messageMenu.close();
                            }
                        }
                    }
                    QQC2.ToolButton {
                        Layout.fillWidth: true
                        Layout.preferredWidth: reactionRow.cell
                        Layout.preferredHeight: reactionRow.cell
                        icon.name: "list-add"
                        icon.width: Math.round(reactionRow.cell * 0.84)
                        icon.height: Math.round(reactionRow.cell * 0.84)
                        display: QQC2.AbstractButton.IconOnly
                        text: qsTr("Other reaction…")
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
                // (nobody else has an unsent message to see it on)
                visible: page.canDo("react") && !messageMenu.unsent
                height: visible ? implicitHeight : 0
            }
            QQC2.MenuSeparator { visible: page.canDo("react") && !messageMenu.unsent; height: visible ? implicitHeight : 0 }
            MessageMenuItem {
                text: qsTr("Reply")
                icon.name: "mail-reply-sender"
                enabled: !messageMenu.m.revoked && !page.readOnly && !messageMenu.unsent
                onTriggered: { composer.replyTo = messageMenu.m; composer.editing = null; composer.focusInput(); }
            }
            MessageMenuItem {
                text: qsTr("Edit")
                icon.name: "document-edit"
                visible: H.canEdit(messageMenu.m, Desktop.now()) && !messageMenu.unsent
                height: visible ? implicitHeight : 0
                onTriggered: composer.startEdit(messageMenu.m)
            }
            MessageMenuItem {
                text: qsTr("Copy text")
                icon.name: "edit-copy"
                visible: !!messageMenu.m.text
                height: visible ? implicitHeight : 0
                onTriggered: Desktop.copyText(messageMenu.m.text)
            }
            MessageMenuItem {
                text: qsTr("Copy image")
                icon.name: "edit-copy"
                visible: !!messageMenu.m && (messageMenu.m.body_case === "image" || messageMenu.m.body_case === "sticker") && !messageMenu.m.revoked
                height: visible ? implicitHeight : 0
                onTriggered: page.copyImage(messageMenu.m)
            }
            MessageMenuItem {
                text: qsTr("Forward…")
                icon.name: "mail-forward"
                visible: !messageMenu.m.revoked && !messageMenu.unsent
                height: visible ? implicitHeight : 0
                onTriggered: forwardDialog.need().forward(messageMenu.m)
            }
            MessageMenuItem {
                text: qsTr("Download")
                icon.name: "download"
                visible: (!!H.mediaOf(messageMenu.m || {}) && !messageMenu.media.path && !messageMenu.media.downloading)
                         || (!!messageMenu.m && messageMenu.m.body_case === "album" && !!messageMenu.m.album
                             && messageMenu.m.album.items.some(i => { const f = H.mediaOf(i) || {}; return !f.path && !f.downloading; }))
                height: visible ? implicitHeight : 0
                onTriggered: H.mediaIdsOf(messageMenu.m).forEach(id => Messenger.call("media_download", {message_id: id}))
            }
            MessageMenuItem {
                readonly property bool toGallery: root.goesToGallery(messageMenu.media.path)
                text: toGallery ? qsTr("Save in the gallery") : qsTr("Save as…")
                icon.name: "document-save-as"
                visible: !!messageMenu.media.path
                height: visible ? implicitHeight : 0
                onTriggered: {
                    if (toGallery) {
                        root.saveInGallery(messageMenu.media.path);
                        return;
                    }
                    saveDialog.path = messageMenu.media.path;
                    saveDialog.currentFile = Desktop.saveTarget(messageMenu.media.path);
                    saveDialog.open();
                }
            }
            MessageMenuItem {
                readonly property int many: page.albumOf(messageMenu.m).length
                text: qsTr("Save the whole album (%1)").arg(many)
                icon.name: "document-save-all"
                visible: many > 1
                height: visible ? implicitHeight : 0
                onTriggered: page.saveAlbum(messageMenu.m)
            }
            MessageMenuItem {
                text: qsTr("Show in folder")
                icon.name: "folder-open"
                visible: !!messageMenu.media.path && Qt.platform.os !== "android"
                height: visible ? implicitHeight : 0
                onTriggered: Desktop.showInFolder(messageMenu.media.path)
            }
            MessageMenuItem {
                text: messageMenu.m.starred ? qsTr("Unstar") : qsTr("Star")
                icon.name: "starred-symbolic"
                visible: page.canDo("star") && !messageMenu.unsent
                height: visible ? implicitHeight : 0
                onTriggered: Messenger.call("message_star", {message_id: messageMenu.m.id, starred: !messageMenu.m.starred})
            }
            QQC2.MenuSeparator {}
            MessageMenuItem {
                text: messageMenu.m.status === "MESSAGE_STATUS_FAILED" ? qsTr("Remove unsent message") : qsTr("Cancel sending")
                icon.name: "dialog-cancel"
                visible: messageMenu.unsent
                height: visible ? implicitHeight : 0
                // (of an album: its files that are not there yet)
                onTriggered: {
                    const unsent = H.idsOf(messageMenu.m).filter(id => messages.pendingIds.indexOf(id) >= 0 || messages.failedIds.indexOf(id) >= 0);
                    page.takeBack(unsent.length > 0 ? unsent : [messageMenu.m.id]);
                }
            }
            MessageMenuItem {
                text: messageMenu.stands > 1 ? qsTr("Delete %n for me", "", messageMenu.stands) : qsTr("Delete for me")
                icon.name: "edit-delete"
                visible: !messageMenu.unsent && page.canDo("delete_for_me")
                height: visible ? implicitHeight : 0
                onTriggered: messageMenu.stands > 1 ? deleteMineDialog.open() : page.deleteMessages(H.idsOf(messageMenu.m), "message_delete")
            }
            MessageMenuItem {
                text: messageMenu.stands > 1 ? qsTr("Delete %n for everyone", "", messageMenu.stands) : qsTr("Delete for everyone")
                icon.name: "edit-delete-remove"
                visible: !!messageMenu.m.from_me && !messageMenu.m.revoked && !messageMenu.unsent
                height: visible ? implicitHeight : 0
                onTriggered: deleteDialog.open()
            }
        }
    }

    OnDemand {
        id: forwardDialog
        what: ForwardDialog {
            chats: root.app.chatsFor(Messenger.serviceOf(page.linked ? (page.menuMessage.id || "") : page.chatId))
            onForwarded: n => root.showPassiveNotification(n > 1 ? qsTr("Forwarded to %1 chats").arg(n) : qsTr("Forwarded"))
            onFailed: text => root.showError(qsTr("Could not forward: %1").arg(text))
        }
    }

    // any emoji as a reaction, from the menu's "+"
    OnDemand {
        id: reactionPicker
        what: EmojiPicker {
            closeOnPick: true
            x: (page.width - width) / 2
            y: (page.height - height) / 2
            onPicked: e => Messenger.call("message_react", {message_id: page.menuMessage.id, emoji: e})
        }
    }

    OnDemand {
        id: deleteDialog
        what: PromptBox {
            title: qsTr("Delete for everyone?")
            readonly property int howMany: H.idsOf(page.menuMessage || {id: ""}).length
            subtitle: howMany > 1 ? qsTr("%n message(s), every photo and video of this bubble, will disappear for everyone in the chat.", "", howMany)
                                : qsTr("The message will disappear for everyone in the chat.")
            standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
            onAccepted: page.deleteMessages(H.idsOf(page.menuMessage), "message_revoke")
        }
    }

    OnDemand {
        id: deleteMineDialog
        what: PromptBox {
            readonly property int howMany: H.idsOf(page.menuMessage || {id: ""}).length
            title: qsTr("Delete for me?")
            subtitle: qsTr("%n message(s), every photo and video of this bubble, will be deleted here. For one of them, right-click it.", "", howMany)
            standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
            onAccepted: page.deleteMessages(H.idsOf(page.menuMessage), "message_delete")
        }
    }

    FileDialog {
        id: saveDialog
        property string path
        fileMode: FileDialog.SaveFile
        onAccepted: if (!Desktop.saveCopy(path, selectedFile)) root.showError(qsTr("Could not save the file"))
    }

    // --- layout
    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // header: who, what they're doing, and the pane's own actions
        // the service's colour above the header: which app this chat is on
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 3
            visible: !Desktop.phone
            color: Messenger.colorForId(page.chatId)
        }
        QQC2.ToolBar {
            Layout.fillWidth: true
            position: QQC2.ToolBar.Header
            contentItem: RowLayout {
                spacing: Desktop.phone ? Kirigami.Units.smallSpacing : Kirigami.Units.largeSpacing
                QQC2.ToolButton {
                    visible: Desktop.phone
                    icon.name: "go-previous"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Back to chats")
                    onClicked: root.showList()
                }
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
                        color: page.typingText ? Kirigami.Theme.positiveTextColor : Qt.alpha(Kirigami.Theme.textColor, 0.75)
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
                QQC2.ToolButton {
                    icon.name: "edit-find"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Search in this chat")
                    checkable: true
                    checked: page.searching
                    QQC2.ToolTip.text: text + " (Ctrl+F)"
                    QQC2.ToolTip.visible: hovered
                    onClicked: page.searching ? page.closeSearch() : page.openSearch()
                }
                QQC2.ToolButton {
                    visible: page.inGroup
                    icon.name: "window-new"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Open in its own tab")
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: Workspace.detachChat(page.chatId)
                }
                QQC2.ToolButton {
                    icon.name: "overflow-menu"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Chat")
                    onClicked: chatMenu.need().popup()
                    OnDemand {
                        id: chatMenu
                        what: ScaledMenu {
                            QQC2.MenuItem {
                                text: page.chat.muted ? qsTr("Unmute") : qsTr("Mute")
                                icon.name: page.chat.muted ? "notifications" : "notifications-disabled"
                                onTriggered: Messenger.call("chat_mute", {chat_id: page.chatId, muted: !page.chat.muted, duration_ms: 0})
                            }
                            QQC2.MenuItem {
                                text: page.chat.pinned ? qsTr("Unpin") : qsTr("Pin")
                                icon.name: "pin"
                                onTriggered: Messenger.call("chat_pin", {chat_id: page.chatId, pinned: !page.chat.pinned})
                            }
                            QQC2.MenuItem {
                                visible: page.linked
                                height: visible ? implicitHeight : 0
                                text: qsTr("Change the linked chats…")
                                icon.name: "document-edit"
                                onTriggered: root.openLinked(page.chatId)
                            }
                            QQC2.MenuItem {
                                visible: !page.linked
                                height: visible ? implicitHeight : 0
                                text: page.chat.archived ? qsTr("Unarchive") : qsTr("Archive")
                                icon.name: "archive-insert"
                                onTriggered: Messenger.call("chat_archive", {chat_id: page.chatId, archived: !page.chat.archived})
                            }
                            QQC2.MenuItem {
                                visible: !!page.chat.blockable
                                height: visible ? implicitHeight : 0
                                text: page.blocked ? qsTr("Unblock") : qsTr("Block…")
                                icon.name: page.blocked ? "dialog-ok-apply" : "dialog-cancel"
                                onTriggered: root.blockChat(page.chat)
                            }
                            QQC2.MenuSeparator {}
                            QQC2.MenuItem {
                                visible: page.inGroup
                                height: visible ? implicitHeight : 0
                                text: qsTr("Open in its own tab")
                                icon.name: "window-new"
                                onTriggered: Workspace.detachChat(page.chatId)
                            }
                            QQC2.MenuItem {
                                visible: !Desktop.phone
                                height: visible ? implicitHeight : 0
                                text: page.inGroup ? qsTr("Close this chat") : qsTr("Close tab")
                                icon.name: "tab-close"
                                onTriggered: Workspace.closeChat(page.chatId)
                            }
                        }
                    }
                }
                QQC2.ToolButton {
                    visible: page.inGroup
                    icon.name: "tab-close"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Close this chat")
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: Workspace.closeChat(page.chatId)
                }
            }
        }

        // the search bar: the query, where we are among the hits, the arrows
        QQC2.ToolBar {
            visible: page.searching
            Layout.fillWidth: true
            position: QQC2.ToolBar.Header
            contentItem: RowLayout {
                QuietSearchField {
                    // Ctrl+F is the chat's search (ChatPane)
                    shortcuts: []
                    id: searchField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Search in this chat…")
                    // no live search: on a pause in typing
                    autoAccept: false
                    onTypedChanged: searchDelay.restart()
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Escape) {
                            event.accepted = true;
                            page.closeSearch();
                        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            event.accepted = true;
                            if (searchDelay.running) {
                                searchDelay.stop();
                                page.runSearch(false);
                            } else {
                                page.stepHit(!(event.modifiers & Qt.ShiftModifier));
                            }
                        }
                    }
                }
                QQC2.Label {
                    visible: searchField.typed.trim().length > 0 && !page.hitsLoading
                    text: page.hits.length === 0 ? qsTr("Nothing found")
                        : qsTr("%1 of %2").arg(page.hitIndex + 1).arg(page.hits.length + (page.hitsMore ? "+" : ""))
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
                }
                QQC2.BusyIndicator {
                    visible: page.hitsLoading
                    running: visible
                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                    Layout.preferredWidth: Kirigami.Units.iconSizes.small
                }
                QQC2.ToolButton {
                    icon.name: "go-up"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Older")
                    enabled: page.hits.length > 0 && (page.hitIndex < page.hits.length - 1 || page.hitsMore)
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: page.stepHit(true)
                }
                QQC2.ToolButton {
                    icon.name: "go-down"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Newer")
                    enabled: page.hitIndex > 0
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: page.stepHit(false)
                }
                QQC2.ToolButton {
                    icon.name: "dialog-close"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Close search")
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    onClicked: page.closeSearch()
                }
            }
        }

        // the transcript over the chosen wallpaper
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            Image {
                // tiles are drawn at the screen's real pixels (sharp even on a
                // 150-200% display): a built-in one decoded at its logical
                // width times the scale, an own one 1:1; a photo is just
                // cropped to the pane
                // the network's own background, or the common one
                readonly property var wall: Settings.backgroundFor(Messenger.serviceOf(page.chatId), Settings.serviceBackgrounds)
                // (never more pixels than a built-in one's file has, twice its
                // logical width: Qt makes no picture larger, and the part cut
                // out below would be another one on a phone's dense screen)
                readonly property real k: !wall.tiled ? 1 : wall.tileLogicalWidth > 0 ? Math.min(2, Screen.devicePixelRatio) : Screen.devicePixelRatio
                width: parent.width * k
                height: parent.height * k
                scale: 1 / k
                transformOrigin: Item.TopLeft
                visible: wall.source.toString() !== ""
                source: wall.source
                fillMode: wall.tiled ? Image.Tile : Image.PreserveAspectCrop
                // a tile at its own size (an own huge one capped at 2048 px);
                // a filling photo at the window's size in steps of 512 px, the
                // same for every pane: one decode for the whole group, and
                // none again for each small change of a pane's size
                sourceSize.width: wall.tiled
                    ? (wall.tileLogicalWidth > 0 ? Math.round(wall.tileLogicalWidth * k) : wall.tileDecodeWidth)
                    : Math.ceil(Math.max(Window.width, Window.height) * Screen.devicePixelRatio / 512) * 512
                // of a tile larger than the pane only the part in sight (its
                // middle, where the tiling puts it), in steps of 256 px: the
                // graphics driver keeps a copy of all it is given
                readonly property real tileScale: wall.tileLogicalWidth > 0 ? k : 1
                readonly property int tileWidth: wall.tiled ? Math.round(wall.tileSize.width * tileScale) : 0
                readonly property int tileHeight: wall.tiled ? Math.round(wall.tileSize.height * tileScale) : 0
                readonly property int clipWidth: Math.min(tileWidth, Math.ceil(width / 256) * 256)
                readonly property int clipHeight: Math.min(tileHeight, Math.ceil(height / 256) * 256)
                sourceClipRect: clipWidth > 0 && clipHeight > 0 && (clipWidth < tileWidth || clipHeight < tileHeight)
                    ? Qt.rect(Math.floor((tileWidth - clipWidth) / 2), Math.floor((tileHeight - clipHeight) / 2), clipWidth, clipHeight)
                    : undefined
                // (no flash of nothing when a resize asks for another part)
                retainWhileLoading: true
                opacity: wall.backgroundOpacity
                asynchronous: true
                cache: true
            }

            // (not in the view: it would take this for what it scrolls)
            FrameAnimation {
                property int frames: 0
                property real since: Date.now()
                running: !transcript.there
                onTriggered: {
                    if (!page.ready && Date.now() - since < 250)
                        return;
                    if (++frames > 1)
                        transcript.there = true;
                }
            }
            QQC2.ScrollView {
                id: transcript
                anchors.fill: parent
                // in a window a chat's messages fade in once they are there
                // (on a phone the whole of it slides in)
                property bool there: Desktop.phone || !Motion.on
                opacity: there ? 1 : 0
                layer.enabled: opacity > 0 && opacity < 1
                Behavior on opacity { NumberAnimation { duration: Motion.ms(140); easing.type: Easing.OutCubic } }

                QQC2.ScrollBar.vertical.policy: QQC2.ScrollBar.AlwaysOff

                ListView {
                    id: list
                    // panes sit next to each other: nothing may spill out
                    clip: true
                    property bool wantOlder: false
                    property bool wasAtNewest: true
                    // lower or higher (a phone's keyboard, a composer of more
                    // lines): what stood at the bottom stays there, or the
                    // keyboard would cover the newest
                    property real heldHeight: 0
                    property real heldBottom: 0
                    // at the newest until somebody moves away from it. (Not by
                    // where it is alone: a keyboard that comes up in many steps
                    // left it a little off after each, and it stayed there)
                    property bool held: true
                    onContentYChanged: {
                        if (height !== heldHeight)
                            return;
                        heldBottom = contentY + height;
                        if (atNewestEdge())
                            held = true;
                        else if (moving || !settling.running)
                            held = false;
                    }
                    Timer {
                        id: settling
                        interval: 200
                        onTriggered: if (list.held) list.positionViewAtBeginning()
                    }
                    onHeightChanged: {
                        const first = heldHeight <= 0;
                        heldHeight = height;
                        if (first || height <= 0 || count === 0)
                            return;
                        const end = originY + contentHeight + bottomMargin;
                        if (held) {
                            settling.restart();
                            positionViewAtBeginning();
                            Qt.callLater(positionViewAtBeginning);
                        } else {
                            contentY = Math.max(originY - topMargin, Math.min(end, heldBottom) - height);
                        }
                    }
                    // scrolled all the way down (the newest at the bottom, give
                    // or take a few pixels)? Only then does an update keep the
                    // view at the bottom: with the newest merely still in sight,
                    // scrolling up a little got pulled back down by the next
                    // update, e.g. the older rows the scroll itself asked for
                    function atNewestEdge() {
                        if (count === 0)
                            return true;
                        const bottom = originY + contentHeight + bottomMargin;
                        // (put at the newest it stops short of the margin under it)
                        return bottom - (contentY + height) < bottomMargin + Kirigami.Units.smallSpacing * 2;
                    }
                    // at the oldest: what the network has before it, too (the
                    // bubbles there may have been built long ago, and ask no
                    // more). A chat that does not fill the view has a button
                    onAtYBeginningChanged: {
                        if (atYBeginning && count > 0 && contentHeight > height)
                            page.loadOlder();
                    }
                    // (what is above the oldest bubble, the button or the
                    // spinner, comes and goes)
                    function atOldestEdge() {
                        const above = topMargin + (footerItem ? footerItem.height : 0);
                        return count > 0 && contentY - originY <= above + Kirigami.Units.smallSpacing;
                    }
                    model: messages
                    verticalLayoutDirection: ListView.BottomToTop
                    spacing: 0
                    topMargin: Kirigami.Units.largeSpacing
                    bottomMargin: Kirigami.Units.largeSpacing
                    // half a screen ready on each side: every live bubble is walked on
                    // each scrolled frame, so more of them costs at 165 Hz
                    // (a finger's flick runs through more than a wheel does: a whole one)
                    cacheBuffer: Desktop.phone ? height : height / 2
                    // bubbles scrolled out are kept and handed the next row
                    // instead of being destroyed and built again: building and
                    // tearing down was most of the GUI thread while scrolling
                    reuseItems: true
                    boundsBehavior: Flickable.StopAtBounds

                    delegate: MessageDelegate {
                        required property var model
                        width: ListView.view.width
                        groups: messages
                        isGroup: page.isGroup
                        linked: page.linked
                        // (not what is meant to disappear)
                        keepsMedia: Qt.platform.os === "android" && Settings.saveToGallery && !(page.chat.ephemeral_secs > 0)
                        peerAvatar: page.isGroup ? "" : (page.chat.avatar_path || "")
                        selfAvatar: page.selfRow.avatar_path || ""
                        selfName: page.selfRow.push_name || ""
                        // (asked again when rows come or go, or this one changes)
                        seams: (messages.count, model.item, messages.seams(index))
                        flashed: page.flashId !== "" && page.flashId === model.id
                        onContextMenuRequested: (message, at) => {
                            page.menuMessage = message;
                            messageMenuHolder.need().popup();
                        }
                        onOpenMedia: message => page.showMedia(message)
                        onOpenAlbumMedia: (message, items) => page.showMedia(message, items)
                        onReplyRequested: message => {
                            composer.replyTo = message;
                            composer.editing = null;
                            composer.focusInput();
                        }
                        function nearOldest() {
                            if (index >= messages.count - (Desktop.phone ? 25 : 5)) {
                                list.wantOlder = true;
                                page.loadOlder();
                            }
                        }
                        Component.onCompleted: nearOldest()
                        ListView.onReused: nearOldest()
                    }

                    header: Item {
                        // BottomToTop: the header sits at the bottom, under the newest
                        width: ListView.view.width
                        // plus room under the newest bubble for the emoji hints,
                        // which float there instead of pushing the transcript
                        // up; part of the content, so "go to newest" shows it
                        height: (page.typingText ? typingBubble.height + Kirigami.Units.smallSpacing : 0) + composer.hintRoom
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
                                visible: !rows.ready || !!page.chat.loading_older
                                running: visible
                            }
                            QQC2.Button {
                                Layout.alignment: Qt.AlignHCenter
                                visible: rows.ready && rows.windowSize >= page.cap && !rows.exhausted
                                text: qsTr("Find older messages by searching")
                                flat: true
                                enabled: false
                            }
                            QQC2.Button {
                                Layout.alignment: Qt.AlignHCenter
                                visible: rows.ready && rows.exhausted && !page.chat.history_exhausted
                                         && !page.chat.loading_older
                                text: qsTr("Load older messages")
                                icon.name: "view-history"
                                onClicked: Messenger.call("chat_request_older", {chat_id: page.chatId})
                            }
                        }
                    }

                    Kirigami.PlaceholderMessage {
                        anchors.centerIn: parent
                        visible: rows.ready && messages.count === 0
                        text: qsTr("No messages")
                        icon.name: "dialog-messages"
                    }
                }
            }

            // not tied to the list's pixels: bubbles differ in height and
            // are built only near the screen, so the list's content height
            // is a guess that changes with every bubble built, and a bar
            // following it grew, shrank and jumped under the mouse. Here
            // its handle has one length whatever the chat's, and stands
            // where the messages in sight are among all that are loaded;
            // dragged, it picks a message the same way
            ThinScrollBar {
                id: chatBar
                z: 1
                orientation: Qt.Vertical
                x: transcript.mirrored ? 0 : transcript.width - width
                y: transcript.topPadding
                height: transcript.availableHeight
                // set from the list, not by a hand on the bar
                property bool syncing: false
                size: Math.min(0.5, Kirigami.Units.gridUnit * 3 / Math.max(1, height))
                visible: list.contentHeight > list.height
                // a phone shows it while the chat moves
                interactive: opacity > 0
                opacity: !Desktop.phone || pressed || list.moving || lingers.running ? 1 : 0
                Behavior on opacity { enabled: Desktop.phone; NumberAnimation { duration: Motion.ms(200) } }
                Timer { id: lingers; interval: 1000 }
                property int counted: 0
                property real shift: 0
                onShiftChanged: follow()
                NumberAnimation { id: glide; target: chatBar; property: "shift"; to: 0; duration: Motion.ms(400); easing.type: Easing.OutCubic }
                // how many messages lie below this height of the list, the
                // one there by its part
                function below(y) {
                    const item = list.itemAt(list.width / 2, y);
                    return item ? item.index + Math.max(0, Math.min(1, (item.y + item.height - y) / Math.max(1, item.height))) : -1;
                }
                function follow() {
                    if (pressed || list.count === 0)
                        return;
                    // (none there: the room past the oldest or the newest)
                    let under = below(list.contentY + list.height - 1), over = below(list.contentY + 1);
                    if (under < 0 && over < 0)
                        return;
                    under = Math.max(0, under);
                    over = over < 0 ? 0 : list.count - over;
                    const at = (1 - size) * (over + under > 0 ? over / (over + under) : 1);
                    // (older ones have come in, and all stand elsewhere: it
                    // glides there)
                    if (list.count !== counted) {
                        const from = position;
                        counted = list.count;
                        glide.stop();
                        shift = visible ? from - at : 0;
                        glide.start();
                    }
                    syncing = true;
                    position = Math.max(0, Math.min(1 - size, at + shift));
                    syncing = false;
                }
                onPositionChanged: {
                    if (syncing || !pressed || list.count === 0)
                        return;
                    const room = Math.max(0.0001, 1 - size);
                    const f = Math.max(0, Math.min(1, position / room));
                    // top of the bar the oldest, bottom the newest (row 0)
                    if (f >= 0.999)
                        list.positionViewAtBeginning();
                    else if (f <= 0.001)
                        list.positionViewAtEnd();
                    else
                        list.positionViewAtIndex(Math.round((1 - f) * (list.count - 1)), ListView.Center);
                }
                onPressedChanged: {
                    if (!pressed) {
                        lingers.restart();
                        Qt.callLater(follow);
                    }
                }
                onSizeChanged: follow()
                Connections {
                    target: list
                    function onContentYChanged() { chatBar.follow() }
                    function onMovingChanged() { if (!list.moving) lingers.restart() }
                    function onCountChanged() { Qt.callLater(chatBar.follow) }
                    function onHeightChanged() { chatBar.follow() }
                }
            }

        }

        // what is on its way for longer than a moment: taken back all at once
        Kirigami.InlineMessage {
            id: sendingBar
            property bool slow: false
            readonly property bool any: messages.pendingIds.length > 0
            onAnyChanged: any ? slowTimer.restart() : (slow = false)
            Timer {
                id: slowTimer
                interval: 1500
                onTriggered: sendingBar.slow = sendingBar.any
            }
            Layout.fillWidth: true
            visible: any && slow
            type: Kirigami.MessageType.Information
            position: Kirigami.InlineMessage.Position.Footer
            text: qsTr("Sending %n message(s)…", "", messages.pendingIds.length)
            actions: [
                Kirigami.Action {
                    text: qsTr("Cancel sending")
                    icon.name: "dialog-cancel"
                    onTriggered: page.takeBack(messages.pendingIds)
                }
            ]
        }

        Kirigami.InlineMessage {
            id: blockedBar
            Layout.fillWidth: true
            visible: page.blocked
            type: Kirigami.MessageType.Information
            position: Kirigami.InlineMessage.Position.Footer
            text: qsTr("This person is blocked")
            actions: [
                Kirigami.Action {
                    text: qsTr("Unblock")
                    icon.name: "dialog-ok-apply"
                    onTriggered: root.blockChat(page.chat)
                }
            ]
        }

        // what did not go out in this chat (its loaded part), all at once
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            // (those the user has seen and wants out of the way)
            property string hidden: ""
            id: failedBar
            visible: messages.failedIds.length > 0 && messages.failedIds.join() !== hidden
            type: Kirigami.MessageType.Warning
            position: Kirigami.InlineMessage.Position.Footer
            text: qsTr("%n message(s) not sent", "", messages.failedIds.length)
            actions: [
                Kirigami.Action {
                    text: messages.failedIds.length > 1 ? qsTr("Send all again") : qsTr("Send again")
                    icon.name: "view-refresh"
                    onTriggered: page.sendAgain(messages.failedIds)
                },
                Kirigami.Action {
                    text: qsTr("Don't send")
                    icon.name: "edit-delete"
                    onTriggered: page.takeBack(messages.failedIds)
                },
                Kirigami.Action {
                    text: qsTr("Hide")
                    icon.name: "dialog-cancel"
                    onTriggered: failedBar.hidden = messages.failedIds.join()
                }
            ]
        }

        Composer {
            id: composer
            Layout.fillWidth: true
            chatId: page.sendTo
            targets: page.linked ? (page.linkedGroup.members || []) : []
            onTargetPicked: chat => {
                // (an answer can't quote another network's message)
                if (composer.replyTo && composer.replyTo.chat_id !== chat)
                    composer.replyTo = null;
                LinkedChats.setTarget(page.chatId, chat);
                composer.focusInput();
            }
            Component.onCompleted: text = Workspace.draft(page.chatId)
            onTextChanged: Workspace.setDraft(page.chatId, text)
            readOnly: page.readOnly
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
                              + (sendingBar.visible ? sendingBar.height : 0) + (failedBar.visible ? failedBar.height : 0) + (blockedBar.visible ? blockedBar.height : 0)
        visible: list.contentHeight > list.height && list.indexAt(list.width / 2, list.contentY + list.height - Kirigami.Units.gridUnit) > 3
        icon.name: "go-down"
        onClicked: list.positionViewAtBeginning()
        z: 10
    }

    // drop files anywhere on the chat to attach them
    DropArea {
        anchors.fill: parent
        enabled: !page.readOnly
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
                text: qsTr("Drop to attach")
            }
        }
    }

    function focusComposer() { composer.focusInput() }
    // (on a phone that would bring its keyboard up over the chat)
    Component.onCompleted: if (focused && !Desktop.phone) Qt.callLater(composer.focusInput)
    onFocusedChanged: if (focused && !Desktop.phone) composer.focusInput()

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
