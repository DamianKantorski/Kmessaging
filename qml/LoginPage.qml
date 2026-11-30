import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.prison as Prison
import WhatevrKde

// subscribing to `login` is what starts the QR pairing
Item {
    id: page

    readonly property var login: loginView.object

    View {
        id: loginView
        view: "login"
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.gridUnit * 4, Kirigami.Units.gridUnit * 36)
        spacing: Kirigami.Units.largeSpacing

        Kirigami.Heading {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Połącz z telefonem")
        }

        QQC2.Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("Na telefonie otwórz WhatsApp → Ustawienia → Połączone urządzenia → Połącz urządzenie i zeskanuj kod.")
        }

        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Kirigami.Units.gridUnit * 16
            Layout.preferredHeight: Layout.preferredWidth
            color: "white"
            radius: Kirigami.Units.cornerRadius

            Prison.Barcode {
                id: qr
                anchors.fill: parent
                anchors.margins: Kirigami.Units.largeSpacing
                visible: page.login.state === "LOGIN_STATE_QR" && !!page.login.qr
                barcodeType: Prison.Barcode.QRCode
                content: page.login.qr || ""
                foregroundColor: "black"
                backgroundColor: "white"
            }

            QQC2.BusyIndicator {
                anchors.centerIn: parent
                visible: !qr.visible
                running: visible
            }
        }

        QQC2.Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: page.login.state === "LOGIN_STATE_FAILED" ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.disabledTextColor
            text: {
                switch (page.login.state) {
                case "LOGIN_STATE_PAIRING": return qsTr("Parowanie…");
                case "LOGIN_STATE_FAILED": return page.login.detail || qsTr("Parowanie nie powiodło się.");
                case "LOGIN_STATE_QR": return qsTr("Kod odświeża się automatycznie.");
                }
                return page.login.detail || "";
            }
        }
    }
}
