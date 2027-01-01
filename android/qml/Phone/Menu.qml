import QtQuick
import QtQuick.Controls.Material as M

M.Menu {
    id: control

    // as wide as its longest entry needs (Material's has one width for all)
    readonly property real widest: {
        let w = 200;
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i);
            if (item && item.visible)
                w = Math.max(w, item.implicitWidth);
        }
        return w;
    }
    implicitWidth: Math.min(widest + leftPadding + rightPadding, parent && parent.Window.window ? parent.Window.window.width - 16 : 400)
    margins: 8
    M.Material.roundedScale: M.Material.LargeScale
    // (Material's grow: that would end at the scale of 1, whatever the app's is)
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 120 }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 100 }
    }
}
