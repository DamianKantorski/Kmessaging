// The phone's look (main.cpp picks it by the name of its module): Qt's Material
// controls, as large as a finger needs, in the app's own palette (Skins) and
// with text as large as the system's. What is not here is Material's as it is.
import QtQuick
import QtQuick.Controls.Material as M

M.ApplicationWindow {
    id: window

    // (not under the system's bars: Material's default is)
    flags: Qt.Window
    M.Material.theme: palette.window.hslLightness < 0.5 ? Material.Dark : M.Material.Light
    M.Material.background: palette.window
    M.Material.foreground: palette.windowText
    M.Material.primary: palette.window
    M.Material.accent: palette.highlight
    color: palette.window
}
