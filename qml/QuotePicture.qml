import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Kmessaging

// What a quoted message showed, small beside its words: the photo, a film's
// still, or the picture of its link's page. No place taken without one.
Item {
    id: root

    property var quote: null    // the row's Quote, null without one
    readonly property real side: Math.round(Kirigami.Units.gridUnit * 2.5)

    // the link's page, as the card under that message has it: fetched here
    // where the network sent none (Settings.linkPreviews)
    property int looked: 0
    readonly property bool asks: !!quote && !!quote.link && !quote.link_title && Settings.linkPreviews > 0
    readonly property var page: asks ? (looked, LinkPreviews.forText(quote.link, Settings.linkPreviews, Settings.linkPreviewSites)) : ({})
    Connections {
        target: LinkPreviews
        enabled: root.asks
        function onPreviewReady(url) {
            if (url === root.quote.link)
                ++root.looked;
        }
    }
    // (beside other words the words say more)
    readonly property string linkTitle: quote && quote.link && quote.text.trim() === quote.link ? (quote.link_title || page.title || "") : ""

    // a film whose network sent no picture: one out of the file
    readonly property var still: quote && quote.video_path && !quote.thumbnail_path
                                 ? (VideoPosters.revision, VideoPosters.of(quote.video_path)) : ({})
    readonly property string path: !quote ? "" : quote.thumbnail_path || still.path || page.thumbnail_path || ""

    visible: path !== "" && picture.status !== Image.Error
    implicitWidth: side
    implicitHeight: side
    Layout.alignment: Qt.AlignVCenter

    Image {
        id: picture
        anchors.fill: parent
        source: root.path ? Desktop.thumbUrl(root.path) : ""
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        sourceSize: Qt.size(Math.ceil(root.side * Screen.devicePixelRatio), Math.ceil(root.side * Screen.devicePixelRatio))
    }
    Rectangle {
        visible: !!root.quote && root.quote.video && picture.status === Image.Ready
        anchors.centerIn: parent
        width: Math.round(root.side * 0.5)
        height: width
        radius: width / 2
        color: Qt.rgba(0, 0, 0, 0.55)
        Kirigami.Icon {
            anchors.centerIn: parent
            width: Math.round(parent.width * 0.7)
            height: width
            source: "media-playback-start"
            color: "white"
            isMask: true
        }
    }
}
