import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// The services, down the left edge: each one's chat list is a tab here.
Rectangle {
    id: rail

    property int whatsappUnread: 0
    property int telegramUnread: 0
    property bool whatsappReady: false
    property bool telegramReady: false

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
        readonly property bool current: Settings.currentService === service

        Layout.fillWidth: true
        implicitHeight: Kirigami.Units.gridUnit * 3.5
        hoverEnabled: true
        onClicked: Settings.currentService = service
        QQC2.ToolTip.text: label + (ready ? "" : " — " + qsTr("not logged in"))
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
                Rectangle {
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

        ServiceButton {
            service: "whatsapp"
            label: "WhatsApp"
            tint: Messenger.colorOf("whatsapp")
            unread: rail.whatsappUnread
            ready: rail.whatsappReady
        }
        ServiceButton {
            service: "telegram"
            label: "Telegram"
            tint: Messenger.colorOf("telegram")
            unread: rail.telegramUnread
            ready: rail.telegramReady
        }
        // through kmessaging-bridged: Messenger, ...
        Repeater {
            model: Bridges.names
            delegate: ServiceButton {
                required property string modelData
                readonly property var client: Bridges.client(modelData)
                service: modelData
                label: client ? client.display : modelData
                tint: Messenger.colorOf(modelData)
                unread: client ? client.unread : 0
                ready: client ? client.ready : false
            }
        }
        Item { Layout.fillHeight: true }
    }

    Shortcut {
        sequence: "Ctrl+Shift+1"
        onActivated: Settings.currentService = "whatsapp"
    }
    Shortcut {
        sequence: "Ctrl+Shift+2"
        onActivated: Settings.currentService = "telegram"
    }
    Shortcut {
        sequence: "Ctrl+Shift+3"
        enabled: Bridges.names.length > 0
        onActivated: Settings.currentService = Bridges.names[0]
    }
    Shortcut {
        sequence: "Ctrl+Shift+4"
        enabled: Bridges.names.length > 1
        onActivated: Settings.currentService = Bridges.names[1]
    }
}
