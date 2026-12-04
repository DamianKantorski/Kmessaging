import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// The tab strip and, under it, the chats of the current tab in a grid that
// reflows with the width. All decisions are Workspace's (C++); this draws.
Item {
    id: view

    readonly property real minPaneWidth: Kirigami.Units.gridUnit * 18

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---------------------------------------------------------- tab strip
        QQC2.ToolBar {
            id: strip
            Layout.fillWidth: true
            visible: Workspace.count > 0
            position: QQC2.ToolBar.Header
            padding: 0
            leftPadding: Kirigami.Units.smallSpacing
            rightPadding: Kirigami.Units.smallSpacing

            // dragging a tab: where it would land
            property int dragFrom: -1
            property int dropIndex: -1
            property string dropMode: ""   // "before", "after", "merge"
            property point dragPoint

            function updateDrop(p) {
                dragPoint = p;
                const lp = tabList.mapFromItem(strip, p.x, p.y);
                const i = tabList.indexAt(lp.x + tabList.contentX, tabList.height / 2);
                if (i < 0) {
                    dropIndex = lp.x < 0 ? 0 : Workspace.count - 1;
                    dropMode = lp.x < 0 ? "before" : "after";
                    return;
                }
                const item = tabList.itemAtIndex(i);
                const rel = (lp.x + tabList.contentX - item.x) / item.width;
                dropIndex = i;
                if (i === dragFrom)
                    dropMode = "";
                else if (rel < 0.28)
                    dropMode = "before";
                else if (rel > 0.72)
                    dropMode = "after";
                else
                    dropMode = "merge";
            }

            function finishDrag() {
                const from = dragFrom, to = dropIndex, mode = dropMode;
                dragFrom = -1;
                dropIndex = -1;
                dropMode = "";
                if (from < 0 || to < 0 || mode === "")
                    return;
                if (mode === "merge") {
                    Workspace.mergeTabs(from, to);
                    return;
                }
                let target = mode === "after" ? to + 1 : to;
                if (target > from)
                    target -= 1;
                Workspace.moveTab(from, target);
            }

            // like a browser: tabs share the width down to a minimum, then the
            // strip scrolls (wheel, or the arrows at its ends, which show
            // there's more than fits); the edge that hides tabs fades out
            contentItem: RowLayout {
                spacing: 0

                QQC2.ToolButton {
                    id: scrollBack
                    visible: tabList.overflows
                    enabled: tabList.contentX > tabList.minX + 0.5
                    icon.name: "arrow-left"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Scroll the tabs left")
                    autoRepeat: true
                    autoRepeatDelay: 300
                    autoRepeatInterval: 120
                    onClicked: tabList.scrollBy(-tabList.tabWidth)
                    Layout.fillHeight: true
                }

                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: tabList.implicitHeight

                    ListView {
                        id: tabList
                        anchors.fill: parent
                        orientation: ListView.Horizontal
                        model: Workspace
                        implicitHeight: Kirigami.Units.gridUnit * 2.4
                        spacing: 2
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        currentIndex: Workspace.currentIndex
                        highlightFollowsCurrentItem: false
                        onCurrentIndexChanged: Qt.callLater(showCurrent)
                        onWidthChanged: Qt.callLater(showCurrent)

                        readonly property real tabWidth: Math.max(Kirigami.Units.gridUnit * 7,
                            Math.min(Kirigami.Units.gridUnit * 15, (width - spacing * (count - 1)) / Math.max(1, count)))
                        readonly property bool overflows: contentWidth > width + 1
                        // a ListView's content need not start at 0 (originX
                        // moves as tabs come and go): scroll between these
                        readonly property real minX: originX
                        readonly property real maxX: originX + Math.max(0, contentWidth - width)
                    // fewer tabs or a wider strip: never left scrolled past the end
                    onMaxXChanged: clampX()
                    onMinXChanged: clampX()
                    function clampX() {
                        if (contentX > maxX || contentX < minX) {
                            scrollAnim.stop();
                            contentX = Math.max(minX, Math.min(maxX, contentX));
                        }
                    }
                        // where an animated scroll is heading
                        property real target: 0

                        function scrollTo(x) {
                            target = Math.max(minX, Math.min(maxX, x));
                            scrollAnim.stop();
                            scrollAnim.from = contentX;
                            scrollAnim.to = target;
                            scrollAnim.start();
                        }
                        function scrollBy(dx) {
                            scrollTo((scrollAnim.running ? target : contentX) + dx);
                        }
                        // the current tab whole in view, scrolled to smoothly
                        function showCurrent() {
                            const item = currentIndex >= 0 ? itemAtIndex(currentIndex) : null;
                            // everything fits (or nothing is laid out yet): no scrolling
                            if (!item || !overflows || width <= 0) {
                                clampX();
                                return;
                            }
                            const left = item.x;
                            const right = left + item.width;
                            if (left < contentX)
                                scrollTo(left);
                            else if (right > contentX + width)
                                scrollTo(right - width);
                        }

                        NumberAnimation {
                            id: scrollAnim
                            target: tabList
                            property: "contentX"
                            duration: Kirigami.Units.longDuration
                            easing.type: Easing.OutCubic
                            // the strip may have changed while it ran
                            onStopped: tabList.clampX()
                        }

                        WheelHandler {
                            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                            onWheel: ev => {
                                // a touchpad scrolls by pixels, a wheel by notches
                                const d = ev.pixelDelta.x !== 0 || ev.pixelDelta.y !== 0
                                    ? -(ev.pixelDelta.y + ev.pixelDelta.x)
                                    : -(ev.angleDelta.y + ev.angleDelta.x) / 120 * tabList.tabWidth * 0.6;
                                if (ev.pixelDelta.x !== 0 || ev.pixelDelta.y !== 0) {
                                    scrollAnim.stop();
                                    tabList.contentX = Math.max(tabList.minX, Math.min(tabList.maxX, tabList.contentX + d));
                                } else {
                                    tabList.scrollBy(d);
                                }
                            }
                        }

                        delegate: TabItem {
                            width: tabList.tabWidth
                            // a little air above and below: the rounded tabs float
                            y: Kirigami.Units.smallSpacing / 2
                            height: tabList.height - Kirigami.Units.smallSpacing
                            dropMode: strip.dropIndex === index ? strip.dropMode : ""
                            dragging: strip.dragFrom === index
                            onDragStarted: strip.dragFrom = index
                            onDragMoved: p => strip.updateDrop(strip.mapFromItem(this, p.x, p.y))
                            onDragFinished: strip.finishDrag()
                        }
                    }

                    // fading edges where tabs go on out of sight
                    Rectangle {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: Kirigami.Units.gridUnit * 1.5
                        z: 5
                        visible: tabList.contentX > tabList.minX + 0.5
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Kirigami.Theme.backgroundColor }
                            GradientStop { position: 1; color: Qt.alpha(Kirigami.Theme.backgroundColor, 0) }
                        }
                    }
                    Rectangle {
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: Kirigami.Units.gridUnit * 1.5
                        z: 5
                        visible: tabList.contentX < tabList.maxX - 0.5
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Qt.alpha(Kirigami.Theme.backgroundColor, 0) }
                            GradientStop { position: 1; color: Kirigami.Theme.backgroundColor }
                        }
                    }
                }

                QQC2.ToolButton {
                    id: scrollOn
                    visible: tabList.overflows
                    enabled: tabList.contentX < tabList.maxX - 0.5
                    icon.name: "arrow-right"
                    display: QQC2.AbstractButton.IconOnly
                    text: qsTr("Scroll the tabs right")
                    autoRepeat: true
                    autoRepeatDelay: 300
                    autoRepeatInterval: 120
                    onClicked: tabList.scrollBy(tabList.tabWidth)
                    Layout.fillHeight: true
                }
            }

            // what's being dragged, under the pointer
            Rectangle {
                visible: strip.dragFrom >= 0
                x: strip.dragPoint.x - width / 2
                y: (strip.height - height) / 2
                z: 10
                width: tabList.tabWidth * 0.8
                height: tabList.height * 0.8
                radius: Kirigami.Units.cornerRadius
                color: Qt.alpha(Kirigami.Theme.highlightColor, 0.35)
                border.color: Kirigami.Theme.highlightColor
                QQC2.Label {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.largeSpacing
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    text: strip.dropMode === "merge" ? qsTr("Group together") : qsTr("Move")
                }
            }
        }

        // ------------------------------------------------------------- panes
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            GridLayout {
                id: grid
                anchors.fill: parent
                visible: Workspace.count > 0
                columns: Workspace.columnsFor(panes.count, width, view.minPaneWidth)
                columnSpacing: 1
                rowSpacing: 1

                Repeater {
                    id: panes
                    model: Workspace.panes
                    delegate: ChatPane {
                        required property int index
                        // the last pane takes what's left of its row
                        Layout.columnSpan: index === panes.count - 1 ? grid.columns - (index % grid.columns) : 1
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        // equal shares of the grid
                        Layout.preferredWidth: 100
                        Layout.preferredHeight: 100
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 12
                        inGroup: panes.count > 1
                    }
                }
            }

            // the lines between panes
            Rectangle {
                anchors.fill: grid
                z: -1
                visible: panes.count > 1
                color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.2)
            }

            Kirigami.PlaceholderMessage {
                anchors.centerIn: parent
                width: parent.width - Kirigami.Units.gridUnit * 4
                visible: Workspace.count === 0
                icon.name: "dialog-messages"
                text: qsTr("Pick a chat from the list")
                explanation: qsTr("A click opens a chat in a new tab. Ctrl+click or the middle mouse button opens it beside the chats of the current tab, to talk to several people at once. Drag a tab onto another to group them.")
            }
        }
    }
}
