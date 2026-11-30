import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import WhatevrKde

// a direct chat with somebody by phone number: check the number is on
// whatsapp, then open the chat (nothing is sent until you write)
Kirigami.Dialog {
    id: dialog

    property bool busy: false
    property string error: ""
    property string openWhenClosed: ""

    title: qsTr("Nowy czat")
    preferredWidth: Kirigami.Units.gridUnit * 22
    padding: Kirigami.Units.largeSpacing
    standardButtons: Kirigami.Dialog.NoButton

    // digits only; nine digits without a country code are taken as Polish
    function normalized(text) {
        const digits = text.replace(/[^\d]/g, "");
        if (!text.trim().startsWith("+") && !text.trim().startsWith("00") && digits.length === 9)
            return "48" + digits;
        return digits.replace(/^00/, "");
    }

    function start() {
        const phone = normalized(field.text);
        if (phone.length < 8) {
            error = qsTr("To nie wygląda na numer telefonu.");
            return;
        }
        error = "";
        busy = true;
        Client.call("contact_check_phone", {phone: phone}, (res, err) => {
            if (err || !res) {
                busy = false;
                error = err ? err.message : qsTr("Nie udało się sprawdzić numeru.");
                return;
            }
            if (!res.registered) {
                busy = false;
                error = qsTr("Numer +%1 nie ma konta WhatsApp.").arg((res.phone || phone).replace(/^\+/, ""));
                return;
            }
            const person = res.person_id ? {id: res.person_id} : {phone: res.phone || phone};
            Client.call("chat_ensure_direct", {person: person}, (r2, e2) => {
                busy = false;
                if (e2 || !r2 || !r2.chat_id) {
                    error = e2 ? e2.message : qsTr("Nie udało się otworzyć czatu.");
                    return;
                }
                // open it once the dialog has handed focus back, so the
                // composer gets the keyboard and not the button that opened us
                dialog.openWhenClosed = r2.chat_id;
                dialog.close();
            });
        });
    }

    onClosed: {
        if (openWhenClosed) {
            const id = openWhenClosed;
            openWhenClosed = "";
            Qt.callLater(() => root.openChat(id));
        }
    }

    onOpened: {
        field.clear();
        error = "";
        busy = false;
        field.forceActiveFocus();
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Numer telefonu z kierunkowym kraju. Dziewięć cyfr bez kierunkowego to numer polski (+48).")
            color: Kirigami.Theme.disabledTextColor
        }

        RowLayout {
            Layout.fillWidth: true
            QQC2.TextField {
                id: field
                Layout.fillWidth: true
                placeholderText: qsTr("np. +48 600 123 456")
                inputMethodHints: Qt.ImhDialableCharactersOnly
                enabled: !dialog.busy
                onAccepted: dialog.start()
                onTextChanged: dialog.error = ""
            }
            QQC2.Button {
                text: qsTr("Otwórz czat")
                icon.name: "go-next"
                enabled: !dialog.busy && field.text.trim().length > 0
                onClicked: dialog.start()
            }
        }

        QQC2.BusyIndicator {
            visible: dialog.busy
            running: visible
            Layout.alignment: Qt.AlignHCenter
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: dialog.error.length > 0
            type: Kirigami.MessageType.Warning
            text: dialog.error
        }
    }
}
