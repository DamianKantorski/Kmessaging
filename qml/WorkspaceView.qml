import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import WhatevrKde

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

            contentItem: ListView {
                id: tabList
                orientation: ListView.Horizontal
                model: Workspace
                implicitHeight: Kirigami.Units.gridUnit * 2.4
                spacing: 2
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                currentIndex: Workspace.currentIndex
                highlightFollowsCurrentItem: false
                onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

                // like a browser: tabs share the width, down to a minimum,
                // then the strip scrolls (wheel works too)
                readonly property real tabWidth: Math.max(Kirigami.Units.gridUnit * 7,
                    Math.min(Kirigami.Units.gridUnit * 15, (width - spacing * (count - 1)) / Math.max(1, count)))

                WheelHandler {
                    onWheel: ev => tabList.contentX = Math.max(0, Math.min(tabList.contentWidth - tabList.width,
                                                                          tabList.contentX - ev.angleDelta.y - ev.angleDelta.x))
                }

                delegate: TabItem {
                    width: tabList.tabWidth
                    height: tabList.height
                    dropMode: strip.dropIndex === index ? strip.dropMode : ""
                    dragging: strip.dragFrom === index
                    onDragStarted: strip.dragFrom = index
                    onDragMoved: p => strip.updateDrop(strip.mapFromItem(this, p.x, p.y))
                    onDragFinished: strip.finishDrag()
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
                    text: strip.dropMode === "merge" ? qsTr("Połącz w grupę") : qsTr("Przenieś")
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
                text: qsTr("Wybierz czat z listy")
                explanation: qsTr("Kliknięcie otwiera czat w nowej karcie. Ctrl+klik albo środkowy przycisk myszy otwiera go obok czatów bieżącej karty, żeby pisać z kilkoma osobami naraz. Kartę można też przeciągnąć na inną, żeby połączyć je w grupę.")
            }
        }
    }
}
