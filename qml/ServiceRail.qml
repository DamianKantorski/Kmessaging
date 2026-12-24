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
    // Session (libsession, in the app), at the end
    // the order down the rail: WhatsApp, Telegram, then the other networks
    // of kmessaging-bridged (Messenger, Instagram, ...)
    readonly property var services: {
        const b = Bridges.names;
        const first = b.indexOf("whatsapp") >= 0 ? ["whatsapp"] : [];
        const rest = first.concat(["telegram"], b.filter(n => n !== "whatsapp"));
        return SessionNet.available ? rest.concat(["session"]) : rest;
    }

    Kirigami.Theme.colorSet: Kirigami.Theme.Header
    Kirigami.Theme.inherit: false
    color: Kirigami.Theme.backgroundColor
    implicitWidth: Kirigami.Units.gridUnit * 5

    component ServiceButton: QQC2.AbstractButton {
        id: button
        required property string service
        required property string label
        required property color tint
        property int unread: 0
        property bool ready: false
        // logged out by the network: a mark over the corner
        property bool loggedOut: false
        readonly property bool current: Settings.currentService === service

        Layout.fillWidth: true
        implicitHeight: Kirigami.Units.gridUnit * 3.5
        hoverEnabled: true
        onClicked: Settings.currentService = service
        QQC2.ToolTip.text: label + (loggedOut ? " — " + qsTr("logged out, log in again") : ready ? "" : " — " + qsTr("not logged in"))
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

        background: Rectangle {
            color: button.current ? Qt.alpha(Kirigami.Theme.highlightColor, 0.18)
                                  : button.hovered ? Qt.alpha(Kirigami.Theme.textColor, 0.07) : "transparent"
            // the current one's mark, against the edge
            Rectangle {
                visible: button.current
                width: 3
                height: parent.height * 0.6
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                radius: 1.5
                color: Kirigami.Theme.highlightColor
            }
        }

        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing / 2
            Item {
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: Kirigami.Units.iconSizes.medium + Kirigami.Units.smallSpacing
                implicitHeight: implicitWidth
                // the network's own mark (tools/make-icons.py)
                Image {
                    id: mark
                    anchors.fill: parent
                    source: ["whatsapp", "telegram", "messenger", "instagram", "session"].indexOf(button.service) >= 0
                            ? "qrc:/networks/" + button.service + ".svg" : ""
                    sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio * Settings.uiScale),
                                        Math.ceil(height * Screen.devicePixelRatio * Settings.uiScale))
                    opacity: button.ready ? 1 : 0.45
                }
                // a network without one (the demo): its letter
                Rectangle {
                    visible: mark.status !== Image.Ready
                    anchors.fill: parent
                    radius: width / 2
                    color: button.tint
                    opacity: button.ready ? 1 : 0.45
                    Text {
                        anchors.centerIn: parent
                        text: button.label.charAt(0)
                        color: "white"
                        font.bold: true
                        font.pixelSize: parent.height * 0.5
                    }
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

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: Kirigami.Units.smallSpacing
        spacing: Kirigami.Units.smallSpacing

        Repeater {
            model: rail.services
            delegate: ServiceButton {
                required property string modelData
                // through kmessaging-bridged, or Telegram (TDLib, in the
                // app), or Session (libsession, in the app)
                readonly property bool isSession: modelData === "session"
                readonly property var client: isSession ? SessionNet : Bridges.client(modelData)
                service: modelData
                label: client ? client.display : "Telegram"
                tint: Messenger.colorOf(modelData)
                unread: client ? client.unread : rail.telegramUnread
                ready: client ? client.ready : rail.telegramReady
                loggedOut: !!client && client.loggedOut === true
            }
        }
        Item { Layout.fillHeight: true }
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
