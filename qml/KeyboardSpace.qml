import QtQuick
import QtQuick.Window

// The footer of a window with something to write in: as high as what a
// phone's keyboard covers of it (Android tells it in the screen's own pixels,
// from the window's top), and nothing elsewhere.
Item {
    implicitHeight: Qt.platform.os === "android" && Qt.inputMethod.visible && Qt.inputMethod.keyboardRectangle.height > 0
                    ? Math.max(0, Window.height - Qt.inputMethod.keyboardRectangle.y / Screen.devicePixelRatio) : 0
}
