import QtQuick

// A menu, a picker or a dialog that is made the first time it is asked for, and
// then stays: a chat has a dozen of them, most never opened, and all of them
// together take longer to make than the chat itself. Its parent is this one's.
Item {
    id: holder

    property Component what
    property var item: null
    readonly property bool opened: item !== null && item.opened
    visible: false

    function need() {
        if (!item)
            item = what.createObject(parent);
        return item;
    }
    function open() {
        need().open();
    }
    function close() {
        if (item)
            item.close();
    }
}
