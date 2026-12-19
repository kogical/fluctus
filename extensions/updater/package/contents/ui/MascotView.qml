// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Renders a mascot sprite from either static (SVG/PNG) or animated (GIF/WebP) assets,
// honoring pixelArt nearest-neighbor scaling and subtle mood motion when animations are enabled.
import QtQuick

Item {
    id: root

    property string sourceUrl: ""
    property bool animatedSource: false
    property bool pixelArt: false
    property bool animateMotion: true
    property string moodKey: "happy"

    readonly property bool shouldBounce: animateMotion && (moodKey === "celebrating" || moodKey === "updating")
    readonly property bool shouldShiver: animateMotion && moodKey === "dramatic"

    Item {
        id: spriteHost
        anchors.fill: parent
        transformOrigin: Item.Center

        SequentialAnimation on y {
            running: root.shouldBounce && root.visible
            loops: Animation.Infinite
            alwaysRunToEnd: true
            NumberAnimation { to: -Math.max(2, root.height * 0.06); duration: 420; easing.type: Easing.OutQuad }
            NumberAnimation { to: 0; duration: 420; easing.type: Easing.InQuad }
        }

        SequentialAnimation on rotation {
            running: root.shouldShiver && root.visible
            loops: Animation.Infinite
            alwaysRunToEnd: true
            NumberAnimation { to: -3; duration: 90 }
            NumberAnimation { to: 3; duration: 180 }
            NumberAnimation { to: 0; duration: 90 }
            PauseAnimation { duration: 1800 }
        }

        Image {
            anchors.fill: parent
            visible: !root.animatedSource
            source: root.animatedSource ? "" : root.sourceUrl
            fillMode: Image.PreserveAspectFit
            smooth: !root.pixelArt
            mipmap: !root.pixelArt
            asynchronous: true
            sourceSize.width: Math.max(32, Math.round(root.width * Screen.devicePixelRatio))
            sourceSize.height: Math.max(32, Math.round(root.height * Screen.devicePixelRatio))
        }

        AnimatedImage {
            anchors.fill: parent
            visible: root.animatedSource
            source: root.animatedSource ? root.sourceUrl : ""
            fillMode: Image.PreserveAspectFit
            smooth: !root.pixelArt
            playing: visible && root.visible
            asynchronous: true
        }
    }
}
