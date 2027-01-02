import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// The services, down the left edge: each one's chat list is a tab here.
Rectangle {
    id: rail

    property int telegramUnread: 0
    property bool telegramReady: false
    // along the bottom of a phone's screen, without "About" (it is in the settings)
    property bool horizontal: false
    signal aboutClicked()
    // Session (libsession, in the app), at the end
    // the order down the rail: WhatsApp, Telegram, then the other networks
    // of kmessaging-bridged (Messenger, Instagram, ...)
    // (the same list stays the same one: a new one would have all that is made
    // of it made again)
    readonly property string order: {
        const b = Bridges.names;
        const first = b.indexOf("whatsapp") >= 0 ? ["whatsapp"] : [];
        const rest = first.concat(["telegram"], b.filter(n => n !== "whatsapp"));
        const all = SessionNet.available ? rest.concat(["session"]) : rest;
        // chats linked across them, once there are any
        return (LinkedChats.groups.length > 0 ? all.concat(["linked"]) : all).join();
    }
    readonly property var services: order.split(",")
    // where a phone's pages are, between two networks while they move
    property real place: 0

    Kirigami.Theme.colorSet: Kirigami.Theme.Header
    Kirigami.Theme.inherit: false
    color: Kirigami.Theme.backgroundColor
    implicitWidth: Kirigami.Units.gridUnit * 5
    implicitHeight: Kirigami.Units.gridUnit * 3.5

    component ServiceButton: QQC2.AbstractButton {
        id: button
        required property string service
        required property string label
        property int unread: 0
        property bool ready: false
        // logged out by the network: a mark over the corner
        property bool loggedOut: false
        readonly property bool current: Settings.currentService === service

        Layout.fillWidth: true
        implicitHeight: Kirigami.Units.gridUnit * 3.5
        // (a finger that stays is no mouse over it: its tip stayed too)
        hoverEnabled: !Desktop.phone
        onClicked: Settings.currentService = service
        QQC2.ToolTip.text: label + (loggedOut ? " — " + qsTr("logged out, log in again") : ready ? "" : " — " + qsTr("not logged in"))
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

        background: Rectangle {
            color: button.hovered && !button.current ? Qt.alpha(Kirigami.Theme.textColor, 0.07) : "transparent"
        }

        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing / 2
            Item {
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: Kirigami.Units.iconSizes.medium + Kirigami.Units.smallSpacing
                implicitHeight: implicitWidth
                NetworkIcon {
                    anchors.fill: parent
                    service: button.service
                    label: button.label
                    opacity: button.ready ? 1 : 0.45
                }
                Rectangle {
                    visible: button.loggedOut
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.rightMargin: -width / 3
                    anchors.bottomMargin: -height / 4
                    height: Kirigami.Units.gridUnit * 0.9
                    width: height
                    radius: height / 2
                    color: Kirigami.Theme.negativeTextColor
                    border.color: rail.color
                    border.width: 1
                    Text {
                        anchors.centerIn: parent
                        text: "!"
                        color: "white"
                        font.pixelSize: parent.height * 0.75
                        font.bold: true
                    }
                }
                // unread, over the corner
                Rectangle {
                    visible: button.unread > 0
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.rightMargin: -width / 3
                    anchors.topMargin: -height / 3
                    height: Kirigami.Units.gridUnit * 0.9
                    width: Math.max(height, badge.implicitWidth + Kirigami.Units.smallSpacing * 2)
                    radius: height / 2
                    color: Kirigami.Theme.highlightColor
                    border.color: rail.color
                    border.width: 1
                    Text {
                        id: badge
                        anchors.centerIn: parent
                        text: button.unread > 99 ? "99+" : button.unread
                        color: Kirigami.Theme.highlightedTextColor
                        font.pixelSize: parent.height * 0.62
                        font.bold: true
                    }
                }
            }
            Text {
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: button.width - Kirigami.Units.smallSpacing
                text: button.label
                elide: Text.ElideRight
                // "Messenger" fits by getting a little smaller
                fontSizeMode: Text.HorizontalFit
                minimumPointSize: Kirigami.Theme.smallFont.pointSize * 0.8
                Layout.preferredWidth: button.width - Kirigami.Units.smallSpacing
                horizontalAlignment: Text.AlignHCenter
                color: Kirigami.Theme.textColor
                opacity: button.current ? 1 : 0.75
                font: Kirigami.Theme.smallFont
            }
        }
    }

    // more networks than fit are scrolled to; there the last one in sight is
    // cut in half, which says that there are more
    Flickable {
        id: strip
        readonly property real least: Kirigami.Units.gridUnit * 4
        readonly property int count: rail.services.length
        readonly property bool over: rail.horizontal && count * least > width
        readonly property real cell: over ? width / (Math.max(1, Math.floor(width / least - 0.5)) + 0.5) : width / Math.max(1, count)

        function showCurrent() {
            const at = rail.horizontal ? rail.place : rail.services.indexOf(Settings.currentService);
            if (over && at >= 0)
                contentX = Math.max(0, Math.min(contentWidth - width, Math.max(Math.min(contentX, at * cell), (at + 1) * cell - width)));
        }

        anchors.fill: parent
        anchors.topMargin: rail.horizontal ? 0 : Kirigami.Units.smallSpacing
        contentWidth: over ? cell * count : width
        contentHeight: rail.horizontal ? height : Math.max(height, grid.implicitHeight)
        flickableDirection: rail.horizontal ? Flickable.HorizontalFlick : Flickable.VerticalFlick
        interactive: contentWidth > width || contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        onOverChanged: if (!over) contentX = 0
        onContentWidthChanged: Qt.callLater(showCurrent)
        Component.onCompleted: showCurrent()

        Connections {
            target: Settings
            function onCurrentServiceChanged() { strip.showCurrent() }
        }
        Connections {
            target: rail
            enabled: rail.horizontal
            function onPlaceChanged() { strip.showCurrent() }
        }

        // the current one's mark, along with the pages
        Rectangle {
            visible: rail.horizontal
            x: rail.place * strip.cell
            width: strip.cell
            height: strip.height
            color: Qt.alpha(Kirigami.Theme.highlightColor, 0.18)
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width * 0.6
                height: 3
                radius: 1.5
                color: Kirigami.Theme.highlightColor
            }
        }

        // down the edge of a window it goes to the one picked
        Rectangle {
            id: mark
            readonly property Item at: buttons.count > 0 ? buttons.itemAt(rail.services.indexOf(Settings.currentService)) : null
            visible: !rail.horizontal && !!at
            width: strip.width
            height: at ? at.height : 0
            y: at ? at.y : 0
            color: Qt.alpha(Kirigami.Theme.highlightColor, 0.18)
            // (not while the window is being laid out)
            property bool settled: false
            Timer { interval: 500; running: true; onTriggered: mark.settled = true }
            Behavior on y { enabled: mark.settled; NumberAnimation { duration: Motion.ms(220); easing.type: Easing.OutCubic } }
            Rectangle {
                width: 3
                height: parent.height * 0.6
                y: (parent.height - height) / 2
                radius: 1.5
                color: Kirigami.Theme.highlightColor
            }
        }

        GridLayout {
            id: grid
            width: strip.contentWidth
            height: strip.contentHeight
            columns: rail.horizontal ? 99 : 1
            rowSpacing: Kirigami.Units.smallSpacing
            columnSpacing: 0
            uniformCellWidths: rail.horizontal

            Repeater {
                id: buttons
                model: rail.services
                delegate: ServiceButton {
                    required property string modelData
                    // through kmessaging-bridged, or Telegram (TDLib, in the
                    // app), or Session (libsession, in the app)
                    readonly property bool isSession: modelData === "session"
                    readonly property bool isLinked: modelData === "linked"
                    readonly property var client: isSession ? SessionNet : Bridges.client(modelData)
                    service: modelData
                    label: isLinked ? qsTr("Linked") : client ? client.display : "Telegram"
                    unread: isLinked ? LinkedChats.unread : client ? client.unread : rail.telegramUnread
                    ready: isLinked || (client ? client.ready : rail.telegramReady)
                    loggedOut: !!client && client.loggedOut === true
                }
            }
            Item { visible: !rail.horizontal; Layout.fillHeight: true }

            // about the app, at the bottom: opens its page in the settings
            QQC2.AbstractButton {
                id: about
                visible: !rail.horizontal
                Layout.fillWidth: true
                Layout.bottomMargin: Kirigami.Units.smallSpacing
                implicitHeight: Kirigami.Units.gridUnit * 3.5
                hoverEnabled: true
                text: qsTr("About")
                onClicked: rail.aboutClicked()
                QQC2.ToolTip.text: qsTr("About Kmessaging")
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                background: Rectangle {
                    color: about.hovered || about.visualFocus ? Qt.alpha(Kirigami.Theme.textColor, 0.07) : "transparent"
                }
                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing / 2
                    Kirigami.Icon {
                        Layout.alignment: Qt.AlignHCenter
                        implicitWidth: Kirigami.Units.iconSizes.medium
                        implicitHeight: implicitWidth
                        source: "help-about"
                    }
                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: about.width - Kirigami.Units.smallSpacing
                        text: about.text
                        elide: Text.ElideRight
                        fontSizeMode: Text.HorizontalFit
                        minimumPointSize: Kirigami.Theme.smallFont.pointSize * 0.8
                        horizontalAlignment: Text.AlignHCenter
                        color: Kirigami.Theme.textColor
                        opacity: 0.75
                        font: Kirigami.Theme.smallFont
                    }
                }
            }
        }
    }

    // Ctrl+Shift+1..9: the services in the rail's order
    Instantiator {
        model: rail.services
        delegate: Shortcut {
            required property string modelData
            required property int index
            enabled: index < 9
            sequence: "Ctrl+Shift+" + (index + 1)
            onActivated: Settings.currentService = modelData
        }
    }
}
