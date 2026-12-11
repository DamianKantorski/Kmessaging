import QtQuick
import org.kde.kirigami as Kirigami

// Kirigami's SearchField with the keys that focus it under our control.
// Kirigami 6.13 (Debian 13, Ubuntu 25.04) has one focusSequence, later ones
// a list, focusSequences: whichever this Kirigami has is set from
// `shortcuts` (empty: no key focuses the field; Ctrl+F stays the chat's).
Kirigami.SearchField {
    id: field
    property var shortcuts: []

    function applyShortcuts() {
        if ("focusSequences" in field)
            field["focusSequences"] = shortcuts;
        else if ("focusSequence" in field)
            field["focusSequence"] = shortcuts.length > 0 ? shortcuts[0] : "";
    }
    onShortcutsChanged: applyShortcuts()
    Component.onCompleted: applyShortcuts()
}
