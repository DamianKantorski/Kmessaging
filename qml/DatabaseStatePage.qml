import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// A network's database and this version of the app do not go together yet: it
// was changed by a newer one ("newer"), or this one has to change it
// ("migrate"; "migrating" while its copy is made).
ColumnLayout {
    id: root

    required property string network
    // "newer", "migrate", "migrating"; anything else: nothing to show
    required property string dataState
    property bool canGoBack: false
    // the copy failed: offer to go on without one
    property bool failed: false
    signal migrate(bool copy)
    signal goBack()

    visible: ["newer", "migrate", "migrating"].indexOf(dataState) >= 0
    spacing: Kirigami.Units.largeSpacing

    QQC2.Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
        text: root.dataState === "newer"
              ? qsTr("Your %1 data was last used by a newer version of Kmessaging, and this one can't read it. Nothing is lost: update the app, or go back to the newer version. The other networks work.").arg(root.network)
              : root.dataState === "migrating"
              ? qsTr("Copying the %1 database…").arg(root.network)
              : qsTr("This version of Kmessaging has a newer %1 library, which has to change the form of the database. Older versions will not open it afterwards. A copy is made first, so that you can go back.").arg(root.network)
    }
    QQC2.BusyIndicator {
        Layout.alignment: Qt.AlignHCenter
        visible: root.dataState === "migrating"
        running: visible
    }
    QQC2.Button {
        Layout.alignment: Qt.AlignHCenter
        visible: root.dataState === "migrate"
        text: qsTr("Change the database")
        icon.name: "update-none"
        onClicked: root.migrate(true)
    }
    QQC2.Button {
        Layout.alignment: Qt.AlignHCenter
        visible: root.dataState === "migrate" && root.failed
        flat: true
        text: qsTr("Change it without a copy")
        onClicked: root.migrate(false)
    }
    QQC2.Button {
        Layout.alignment: Qt.AlignHCenter
        visible: root.dataState === "newer" && root.canGoBack
        text: qsTr("Use the copy from before the change")
        icon.name: "edit-undo"
        onClicked: root.goBack()
    }
    QQC2.Label {
        Layout.fillWidth: true
        visible: root.dataState === "newer" && root.canGoBack
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
        text: qsTr("Messages that came later are fetched again where the network still has them. The newer database is kept as a copy for 30 days.")
        font: Kirigami.Theme.smallFont
    }
}
