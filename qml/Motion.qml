pragma Singleton
import QtQuick
import org.kde.kirigami as Kirigami
import Kmessaging

// How long what moves in the interface takes: the system's say (KDE's
// "Animation speed", also none at all) and the user's own. In milliseconds by
// the clock, whatever the screen refreshes at (main.cpp: the animation driver).
QtObject {
    readonly property bool on: Settings.animations && Kirigami.Units.longDuration > 1
    // the system's: twice as fast at most, and as slow
    readonly property real system: Math.max(0.4, Math.min(2, Kirigami.Units.longDuration / 200))
    readonly property real tempo: system / Settings.animationSpeed
    function ms(usual) { return on ? Math.round(usual * tempo) : 0; }
}
