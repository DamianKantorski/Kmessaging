import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// Every network's chat list, the one of the current network on top.
Item {
    id: lists
    property bool folded: false
    function endSearch() { stack.itemAt(stack.currentIndex).endSearch(); }
    // the list shown is being searched
    readonly property bool searching: stack.count > 0 && !!(stack.itemAt(stack.currentIndex) || {}).searching

    // the networks stand one above the other: theirs come from there
    PageTurn {
        id: turn
        anchors.fill: parent
        z: 1
        down: Kirigami.Units.gridUnit * 3
    }

    StackLayout {
        id: stack
        anchors.fill: parent
        // where each network is in the rail, which has another order
        readonly property var order: ["whatsapp", "telegram"].concat(Bridges.names.filter(n => n !== "whatsapp"), ["session", "linked"])
        property string lastService: ""
        onWantedChanged: {
            const now = Settings.currentService;
            if (lastService !== "" && lastService !== now && !Desktop.phone) {
                turn.play(stack, wanted, order.indexOf(now) - order.indexOf(lastService));
            } else {
                turn.settle();
                currentIndex = wanted;
            }
            lastService = now;
        }
        Component.onCompleted: { currentIndex = wanted; lastService = Settings.currentService; }

        // Telegram, the bridged networks, Session, the linked ones. (Out of one
        // property: of several that change one after another it was a page in
        // between first)
        readonly property int wanted: {
            const service = Settings.currentService, n = Bridges.names.length;
            return service === "linked" ? 2 + n : service === "session" ? 1 + n : 1 + Bridges.names.indexOf(service);
        }

        ChatListPane {
            service: "telegram"
            title: "Telegram"
            chats: root.app.tgChatsView
            collapsed: lists.folded
        }
        Repeater {
            model: Bridges.names
            delegate: ChatListPane {
                required property string modelData
                required property int index
                service: modelData
                title: Bridges.client(modelData).display
                chats: root.app.bridgeChats[index] || null
                collapsed: lists.folded
            }
        }
        ChatListPane {
            service: "session"
            title: "Session"
            chats: root.app.sessionChatsView
            collapsed: lists.folded
        }
        ChatListPane {
            service: "linked"
            title: qsTr("Linked chats")
            chats: root.app.linkedChatsView
            collapsed: lists.folded
        }
    }
}
