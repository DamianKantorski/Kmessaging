import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// One tab of the strip: the avatars and names of its chats, their unread
// count, a close button. Click to show, middle click to close, drag to
// reorder or onto another tab to group, right click for the rest.
QQC2.AbstractButton {
    id: tab

    required property int index
    required property var chats
    required property bool isCurrent
    required property int size
    property string dropMode: ""
    property bool dragging: false

    signal dragStarted()
    signal dragMoved(point p)
    signal dragFinished()

    // what the tab says, refreshed when any of its chats changes
    property string title: ""
    property int unread: 0
    property bool typing: false
    property var avatars: []

    function refresh() {
        const names = [], av = [];
        let n = 0;
        for (let i = 0; i < infos.count; ++i) {
            const o = infos.objectAt(i);
            if (!o)
                continue;
            const c = o.object;
            names.push(c.name || "…");
            if (av.length < 3)
                av.push({path: c.avatar_path || "", name: c.name || "",
                         group: c.type === "CHAT_TYPE_GROUP" || c.type === "CHAT_TYPE_COMMUNITY"});
            if (!c.muted)
                n += c.unread > 0 ? c.unread : (c.marked_unread ? 1 : 0);
        }
        title = names.join(", ");
        avatars = av;
        unread = n;
    }

    Instantiator {
        id: infos
        model: tab.chats
        delegate: View {
            required property string modelData
            view: "chat"
            params: ({chat_id: modelData})
            onObjectChanged: tab.refresh()
        }
        onObjectAdded: tab.refresh()
        onObjectRemoved: tab.refresh()
    }

    // the services its chats are on, chat by chat; and their colours, once each
    property var services: tab.chats.map(c => Messenger.serviceOf(c))
    readonly property var tints: services.filter((s, i) => services.indexOf(s) === i).map(s => Messenger.colorOf(s))
    readonly property color tint: tints.length > 0 ? tints[0] : Kirigami.Theme.highlightColor
    // the marks shown: the networks, once each; a linked chat's are those it
    // is made of (its colour stays its own, so it isn't taken for one of them)
    readonly property var marks: {
        const all = [];
        tab.chats.forEach((c, i) => {
            const group = services[i] === "linked" ? LinkedChats.groups.find(g => g.id === c) : null;
            all.push(...(group ? group.members.map(m => m.service) : [services[i]]));
        });
        return all.filter((s, i) => all.indexOf(s) === i);
    }
    // side by side where there's room; on a narrow tab one over another, so
    // the name still has its place
    readonly property int markSize: 18
    readonly property real markStep: marks.length < 2 ? markSize
        : Math.max(8, Math.min(markSize + 2, (width * 0.3 - markSize) / (marks.length - 1)))
    readonly property real avatarsWidth: Kirigami.Units.iconSizes.smallMedium * (1 + (Math.max(1, avatars.length) - 1) * 0.55)
    // the avatars give way when the marks and the close button need the room
    readonly property bool avatarsFit: marks.length < 3
        || availableWidth - (markSize + markStep * (marks.length - 1)) - avatarsWidth
           - Kirigami.Units.iconSizes.smallMedium - Kirigami.Units.smallSpacing * 5 >= 0

    readonly property bool anyTyping: {
        for (const c of tab.chats)
            if (root.typing[c])
                return true;
        return false;
    }

    hoverEnabled: true
    checkable: false
    opacity: dragging ? 0.5 : 1
    onClicked: Workspace.activateTab(index)

    QQC2.ToolTip.text: title + (size > 1 ? "\n" + qsTr("Group of %n chat(s)", "", size) : "")
    QQC2.ToolTip.visible: hovered && !dragging
    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

    TapHandler {
        acceptedButtons: Qt.MiddleButton
        onTapped: Workspace.closeTab(tab.index)
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus // (a finger has no buttons: it would do)
        onTapped: {
            tabMenu.active = true;
            tabMenu.item.popup();
        }
    }
    DragHandler {
        id: drag
        target: null
        yAxis.enabled: false
        dragThreshold: Kirigami.Units.gridUnit
        onActiveChanged: active ? tab.dragStarted() : tab.dragFinished()
        onCentroidChanged: if (active) tab.dragMoved(centroid.position)
    }

    // clear of the round ends
    readonly property real cornerRadius: Math.round(height * 0.4)
    leftPadding: Math.round(cornerRadius * 0.6)
    rightPadding: Math.round(cornerRadius * 0.6)

    background: Rectangle {
        // rounded like a browser's tabs (Chrome's, nearly a pill)
        radius: tab.cornerRadius
        // tinted with the service's colour, so a WhatsApp and a Telegram
        // chat with the same person can't be mixed up
        color: tab.dropMode === "merge" ? Qt.alpha(Kirigami.Theme.highlightColor, 0.35)
             : tab.isCurrent ? Kirigami.ColorUtils.tintWithAlpha(Kirigami.Theme.backgroundColor, tab.tint, 0.18)
             : Qt.alpha(tab.tint, tab.hovered ? 0.2 : 0.1)
        border.color: tab.dropMode === "merge" ? Kirigami.Theme.highlightColor
                    : tab.isCurrent ? tab.tint : "transparent"
        border.width: tab.dropMode === "merge" ? 2 : 1
        // the current tab's underline, between the corners
        Rectangle {
            visible: tab.isCurrent
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 1
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: parent.radius
            anchors.rightMargin: parent.radius
            height: 2
            radius: 1
            color: tab.tint
        }
        // where a reordered tab would go
        Rectangle {
            visible: tab.dropMode === "before" || tab.dropMode === "after"
            x: tab.dropMode === "before" ? -2 : parent.width - 1
            width: 3
            height: parent.height
            color: Kirigami.Theme.highlightColor
        }
    }

    contentItem: RowLayout {
        spacing: Kirigami.Units.smallSpacing

        // whose chats they are: the networks' marks, once each
        Row {
            spacing: tab.markStep - tab.markSize
            Repeater {
                model: tab.marks
                delegate: NetworkIcon {
                    required property string modelData
                    service: modelData
                    width: tab.markSize
                    height: tab.markSize
                }
            }
        }
        // up to three avatars, overlapping for a group
        Item {
            visible: tab.avatarsFit
            Layout.preferredWidth: tab.avatarsWidth
            Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Repeater {
                model: tab.avatars
                delegate: Avatar {
                    required property var modelData
                    required property int index
                    x: index * Kirigami.Units.iconSizes.smallMedium * 0.55
                    z: -index
                    width: Kirigami.Units.iconSizes.smallMedium
                    height: width
                    path: modelData.path
                    name: modelData.name
                    group: modelData.group
                }
            }
        }

        QQC2.Label {
            Layout.fillWidth: true
            text: tab.title
            elide: Text.ElideRight
            textFormat: Text.PlainText
            font.weight: tab.unread > 0 ? Font.Bold : Font.Normal
            color: tab.anyTyping ? Kirigami.Theme.positiveTextColor : Kirigami.Theme.textColor
        }

        Rectangle {
            visible: tab.unread > 0 && !tab.isCurrent
            radius: height / 2
            color: Kirigami.Theme.positiveTextColor
            Layout.preferredHeight: unreadLabel.implicitHeight + 2
            Layout.preferredWidth: Math.max(Layout.preferredHeight, unreadLabel.implicitWidth + Kirigami.Units.smallSpacing * 2)
            QQC2.Label {
                id: unreadLabel
                anchors.centerIn: parent
                text: tab.unread
                color: "white"
                font: Kirigami.Theme.smallFont
            }
        }

        QQC2.ToolButton {
            icon.name: "tab-close"
            icon.width: Kirigami.Units.iconSizes.small
            icon.height: Kirigami.Units.iconSizes.small
            display: QQC2.AbstractButton.IconOnly
            text: qsTr("Close tab")
            visible: tab.isCurrent || tab.hovered
            Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium + Kirigami.Units.smallSpacing
            Layout.preferredHeight: Layout.preferredWidth
            onClicked: Workspace.closeTab(tab.index)
        }
    }

    // made at the first right click: ready in every tab it was most of
    // the tab, over 1 MB each
    Loader {
        id: tabMenu
        active: false
        sourceComponent: ScaledMenu {
            parent: tab
            QQC2.MenuItem {
                text: qsTr("Close tab")
                icon.name: "tab-close"
                onTriggered: Workspace.closeTab(tab.index)
            }
            QQC2.MenuItem {
                text: qsTr("Close other tabs")
                icon.name: "tab-close-other"
                enabled: Workspace.count > 1
                onTriggered: Workspace.closeOtherTabs(tab.index)
            }
            QQC2.MenuSeparator {}
            QQC2.MenuItem {
                text: qsTr("Split the group into separate tabs")
                icon.name: "view-split-left-right"
                enabled: tab.size > 1
                onTriggered: Workspace.splitTab(tab.index)
            }
            ScaledMenu {
                id: mergeMenu
                title: qsTr("Merge with tab")
                enabled: Workspace.count > 1
                Instantiator {
                    model: Workspace
                    delegate: QQC2.MenuItem {
                        required property int index
                        required property var chats
                        // names of the other tab, from the strip's own copy
                        text: {
                            const other = tab.ListView.view ? tab.ListView.view.itemAtIndex(index) : null;
                            return other ? other.title : qsTr("Tab %1").arg(index + 1);
                        }
                        visible: index !== tab.index
                        height: visible ? implicitHeight : 0
                        onTriggered: Workspace.mergeTabs(tab.index, index)
                    }
                    onObjectAdded: (i, o) => mergeMenu.insertItem(i, o)
                    onObjectRemoved: (i, o) => mergeMenu.removeItem(o)
                }
            }
        }
    }
}
