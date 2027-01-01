import QtQuick
import org.kde.kirigami as Kirigami

// Kirigami's question, with a phone's look on a phone (DialogLook)
Kirigami.PromptDialog {
    id: box
    readonly property QtObject look: DialogLook { dialog: box }
}
