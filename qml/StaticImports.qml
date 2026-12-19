// Not part of the app's QML module. The Windows build links every QML module
// into the .exe (static Qt, packaging/windows); its scan of qml/ finds the
// modules the app imports, and these: the desktop style, which main.cpp
// picks by name (QQuickStyle), and the styles it builds on.
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.Fusion
import QtQuick.Templates
import QtQml.WorkerScript
import org.kde.desktop
import org.kde.kirigami
import org.kde.sonnet

QtObject {}
