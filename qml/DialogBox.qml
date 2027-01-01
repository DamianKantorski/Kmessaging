import QtQuick
import org.kde.kirigami as Kirigami

// Kirigami's dialog, with a phone's look on a phone (DialogLook)
Kirigami.Dialog {
    id: box
    readonly property QtObject look: DialogLook { dialog: box }
}
