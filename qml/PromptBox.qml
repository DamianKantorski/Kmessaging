import QtQuick
import org.kde.kirigami as Kirigami
import Kmessaging

// Kirigami's question, with a phone's look on a phone (DialogLook)
Kirigami.PromptDialog {
    id: box
    // (clear of the round corners)
    contentPadding: Desktop.phone ? Kirigami.Units.cornerRadius * 1.5 : Kirigami.Units.largeSpacing
    readonly property QtObject look: DialogLook { dialog: box }
}
