// baseline: an empty Kirigami window, to tell the toolkit + driver cost from ours
import QtQuick
import org.kde.kirigami as Kirigami
Kirigami.ApplicationWindow {
    width: 1100; height: 750; visible: true
    pageStack.initialPage: Kirigami.ScrollablePage { title: "Pusta" }
}
