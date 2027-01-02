import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// A phone (Desktop.phone): one thing at a time over the whole window. The
// networks' chat lists are pages side by side, moved between by a finger or by
// the row of networks under them, and a chat slides in over them.
Item {
    id: phone

    // ---- the lists' pages, for whoever asks (AppWindow)
    readonly property var pane: pager.currentItem ? pager.currentItem.list : null
    readonly property bool searching: !!pane && pane.searching
    function endSearch() { pane.endSearch(); }

    readonly property bool moves: Motion.on
    // 0 the lists .. 1 the chat
    property real at: 0
    // the one in front, or still on its way out
    property string shown: ""

    // As high as it gets without the keyboard. The list under a chat does not
    // follow the chat's keyboard: it was seen growing as the chat was left
    property real tallest: 0
    onWidthChanged: Qt.callLater(() => { tallest = height; })
    onHeightChanged: if (height > tallest) tallest = height
    readonly property bool typing: root.needsLogin || (!!pane && pane.typing)

    function follow() {
        if (!root.chatShown) {
            if (at === 0) {
                waiting.stop();
                shown = "";
                return;
            }
            waiting.begin();
            return;
        }
        if (shown === Workspace.focusChat && at > 0) {
            slide.turn(1);
            return;
        }
        // made beside the screen, and brought in once it has something to show
        // (or soon, if that takes long): not an empty page first
        shown = Workspace.focusChat;
        if (at === 0)
            waiting.begin();
    }
    Connections {
        target: root
        function onChatShownChanged() { phone.follow() }
    }
    Connections {
        target: Workspace
        function onFocusChatChanged() { if (root.chatShown) phone.follow() }
    }
    Component.onCompleted: if (root.chatShown) { shown = Workspace.focusChat; at = 1; }
    // (in frames drawn, not in time: the first ones with the chat are the long ones)
    FrameAnimation {
        id: waiting
        property real since: 0
        property int settled: 0
        function begin() {
            settled = 0;
            since = Date.now();
            start();
        }
        onTriggered: {
            if (!root.chatShown) {
                // The lists are drawn under the chat first, and the keyboard
                // goes: the window grows with it, which is long work too
                if (phone.height < phone.tallest && Date.now() - since < 300)
                    return;
                if (++settled < 3)
                    return;
                stop();
                slide.turn(0);
                return;
            }
            const chat = chats.itemAt(0);
            if (chat && !chat.ready && Date.now() - since < 250)
                return;
            // its bubbles are made and drawn for the first time in the next
            // ones: before it moves, not while
            if (++settled < 4)
                return;
            stop();
            slide.turn(1);
        }
    }
    NumberAnimation {
        id: slide
        target: phone
        property: "at"
        // (Material's: off gently, and a long way in)
        easing.type: Easing.BezierSpline
        easing.bezierCurve: [0.2, 0, 0, 1, 1, 1]
        function turn(to) {
            stop();
            duration = Motion.ms(340);
            from = phone.at;
            slide.to = to;
            start();
        }
        onFinished: if (phone.at === 0 && !root.chatShown) phone.shown = ""
    }

    // no chat, and none on its way in or out for a moment
    property bool calm: true
    readonly property bool still: at === 0 && !root.chatShown && !waiting.running
    onStillChanged: if (still) calming.restart(); else { calming.stop(); calm = false; }
    Timer { id: calming; interval: 300; onTriggered: phone.calm = true }

    // While one slides over the other, pictures of the two move and they
    // themselves stay, unseen: each text in them is told of each move, and
    // with a chat's worth of them that took a phone three frames' time
    readonly property bool pictures: moves && (waiting.running || slide.running || (at > 0 && at < 1))

    // ---- the lists
    Item {
        id: under
        width: phone.width
        height: phone.typing ? phone.height : phone.tallest
        visible: phone.at < 1 || !root.chatShown

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            ListView {
                id: pager
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                orientation: ListView.Horizontal
                snapMode: ListView.SnapOneItem
                highlightRangeMode: ListView.StrictlyEnforceRange
                highlightMoveDuration: Motion.ms(260)
                highlightMoveVelocity: -1
                boundsBehavior: Flickable.StopAtBounds
                // All of them stay, each where it was scrolled to. (Not by the
                // cacheBuffer: that makes them once it is first moved, under
                // the finger)
                displayMarginBeginning: 100000
                displayMarginEnd: 100000
                // The one on show is made at once, the others one after another
                // a little later, and not while anything moves
                property string first: ""
                property var made: ({})
                function make(service) {
                    if (made[service])
                        return;
                    const all = Object.assign({}, made);
                    all[service] = true;
                    made = all;
                }
                Timer {
                    interval: 400
                    running: true
                    repeat: true
                    onTriggered: {
                        if (pager.moving || pager.place % 1 !== 0 || (phone.at > 0 && phone.at < 1) || waiting.running)
                            return;
                        let next = "", far = 1000;
                        for (let i = 0; i < rail.services.length; ++i) {
                            const sheet = pager.itemAtIndex(i);
                            if (!sheet || (pager.made[sheet.modelData] && !sheet.list))
                                return;
                            if (!pager.made[sheet.modelData] && Math.abs(i - pager.currentIndex) < far) {
                                next = sheet.modelData;
                                far = Math.abs(i - pager.currentIndex);
                            }
                        }
                        if (next !== "")
                            pager.make(next);
                        else
                            interval = 5000;    // (a network turned on later)
                    }
                }
                interactive: !phone.searching && phone.at === 0
                keyNavigationEnabled: false
                model: rail.services
                // where between the pages it is, for the mark under the networks
                readonly property real place: width > 0 ? (contentX - originX) / width : 0

                function goTo(animated) {
                    const to = rail.services.indexOf(Settings.currentService);
                    if (to < 0 || (to === currentIndex && animated))
                        return;
                    if (!animated)
                        highlightMoveDuration = 0;
                    currentIndex = to;
                    if (!animated) {
                        positionViewAtIndex(to, ListView.Beginning);
                        highlightMoveDuration = Qt.binding(() => Motion.ms(260));
                    }
                }
                Component.onCompleted: {
                    first = Settings.currentService;
                    make(first);
                    goTo(false);
                }
                onWidthChanged: Qt.callLater(goTo, false)
                onModelChanged: Qt.callLater(goTo, false)
                // by a finger: the network once the page is there
                onMovementEnded: {
                    const now = rail.services[currentIndex];
                    if (now && Settings.currentService !== now)
                        Settings.currentService = now;
                }
                Connections {
                    target: Settings
                    function onCurrentServiceChanged() { pager.goTo(true) }
                }

                delegate: Item {
                    id: sheet
                    required property string modelData
                    readonly property var client: Bridges.client(modelData)
                    readonly property alias list: content.item
                    // come to before its turn
                    readonly property bool seen: Math.abs(pager.place - index) < 1
                    onSeenChanged: if (seen) pager.make(modelData)
                    required property int index
                    readonly property bool needsLogin: modelData === "linked" ? false : modelData === "session" ? !SessionNet.ready
                                                     : client ? client.needsLogin : !Telegram.ready
                    width: pager.width
                    height: pager.height
                    // (under a chat's way in or out only the one that is seen is
                    // drawn: with all of them each frame took two)
                    visible: seen || phone.calm

                    Loader {
                        id: content
                        anchors.fill: parent
                        active: !!pager.made[sheet.modelData]
                        asynchronous: sheet.modelData !== pager.first
                        sourceComponent: ChatListPane {
                            service: sheet.modelData
                            title: sheet.modelData === "linked" ? qsTr("Linked chats") : sheet.modelData === "session" ? "Session"
                                 : sheet.client ? sheet.client.display : "Telegram"
                            chats: sheet.modelData === "linked" ? root.app.linkedChatsView : sheet.modelData === "session" ? root.app.sessionChatsView
                                 : sheet.client ? root.app.bridgeChats[Bridges.names.indexOf(sheet.modelData)] || null : root.app.tgChatsView
                        }
                    }
                    Loader {
                        anchors.fill: parent
                        z: 1000
                        active: content.active && sheet.needsLogin
                        asynchronous: content.asynchronous
                        sourceComponent: sheet.modelData === "session" ? sessionLogin : sheet.client ? bridgeLogin : telegramLogin
                    }
                    // (the list's own is under the login page)
                    QQC2.ToolButton {
                        z: 1001
                        visible: content.active && sheet.needsLogin
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: Kirigami.Units.smallSpacing
                        icon.name: "configure"
                        icon.width: Math.round(Kirigami.Units.iconSizes.smallMedium * Settings.headerIconScale)
                        icon.height: icon.width
                        text: qsTranslate("SettingsWindow", "Settings")
                        display: QQC2.AbstractButton.IconOnly
                        Accessible.name: text
                        onClicked: root.openSettings()
                    }
                    Component {
                        id: bridgeLogin
                        Rectangle {
                            color: Kirigami.Theme.backgroundColor
                            BridgeLoginPage {
                                anchors.fill: parent
                                client: sheet.client
                            }
                        }
                    }
                    Component {
                        id: telegramLogin
                        Rectangle {
                            color: Kirigami.Theme.backgroundColor
                            TelegramLoginPage { anchors.fill: parent }
                        }
                    }
                    Component {
                        id: sessionLogin
                        Rectangle {
                            color: Kirigami.Theme.backgroundColor
                            SessionLoginPage { anchors.fill: parent }
                        }
                    }
                }
            }
            Kirigami.Separator {
                Layout.fillWidth: true
                visible: rail.visible
            }
            ServiceRail {
                id: rail
                // (a search needs the room for what it finds)
                visible: !phone.searching && !(phone.typing && Qt.inputMethod.visible && Qt.inputMethod.keyboardRectangle.height > 0)
                Layout.fillWidth: true
                horizontal: true
                place: pager.place
                telegramUnread: Telegram.unread
                telegramReady: Telegram.ready
            }
        }
    }

    // Nothing is touched while it moves. (Not by "enabled": that has every item
    // in there work its colours out again, in the first frame of the move)
    MouseArea {
        anchors.fill: parent
        z: 10
        visible: phone.pictures || (phone.at > 0 && !root.chatShown)
        preventStealing: true
        onWheel: wheel => wheel.accepted = true
    }

    // ---- the chat (a pane is one chat's for good, as in the tabs)
    Repeater {
        id: chats
        property Item pane: null
        onItemAdded: (index, item) => pane = item
        onItemRemoved: pane = null
        model: phone.shown !== "" ? [phone.shown] : []
        delegate: ChatPane {
            required property string modelData
            visible: phone.at > 0 || phone.pictures
            width: phone.width
            height: phone.height
            chatId: modelData
            focused: root.chatShown
        }
    }

    // ---- the two on their way
    ShaderEffectSource {
        x: -phone.width * 0.25 * phone.at
        width: under.width
        height: under.height
        visible: phone.pictures
        sourceItem: phone.pictures ? under : null
        hideSource: phone.pictures
    }
    // further back the more of the chat there is
    Rectangle {
        anchors.fill: parent
        visible: phone.pictures
        color: "black"
        opacity: 0.35 * phone.at
    }
    ShaderEffectSource {
        x: phone.width * (1 - phone.at)
        width: phone.width
        height: phone.height
        visible: phone.pictures
        sourceItem: phone.pictures ? chats.pane : null
        hideSource: phone.pictures
    }
}
