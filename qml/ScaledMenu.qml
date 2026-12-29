import QtQuick
import QtQuick.Controls as QQC2
import Kmessaging

// A menu of the main window as large as the rest of it: a menu is drawn above
// the window's content, where the interface scale (AppWindow's zoomed) does
// not reach
QQC2.Menu {
    scale: Settings.uiScale
    transformOrigin: QQC2.Popup.TopLeft
}
