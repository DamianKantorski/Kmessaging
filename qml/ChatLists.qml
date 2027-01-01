import QtQuick
import QtQuick.Layouts
import Kmessaging

// Every network's chat list, the one of the current network on top.
StackLayout {
    id: lists
    property bool folded: false
    function endSearch() { itemAt(currentIndex).endSearch(); }
    // the list shown is being searched
    readonly property bool searching: count > 0 && !!(itemAt(currentIndex) || {}).searching

    // Telegram, the bridged networks, Session
    currentIndex: root.isLinked ? 2 + Bridges.names.length
                  : root.isSession ? 1 + Bridges.names.length
                  : root.bridge ? 1 + Bridges.names.indexOf(Settings.currentService) : 0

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
