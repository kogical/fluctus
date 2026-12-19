// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The track position as a slim bar that grows while hovered; drag or click to seek. MPRIS never
// signals position, so it is re-read twice a second while the track plays and the bar is shown.
import QtQuick
import org.kde.kirigami as Kirigami

import "Style.js" as Style

Item {
    id: scrubber

    property var player: null
    property color accent: Kirigami.Theme.highlightColor
    property color textColor: Kirigami.Theme.textColor
    property real thickness: 4

    readonly property real length: player ? player.length : 0
    readonly property bool seekable: player !== null && player.canSeek && length > 0
    property real position: 0
    readonly property real shown: dragArea.pressed ? dragPosition : position
    property real dragPosition: 0

    implicitHeight: Math.round(thickness * 3)

    function refresh() {
        position = player ? player.currentPosition() : 0;
    }

    Timer {
        interval: 500
        repeat: true
        running: scrubber.visible && scrubber.player !== null && scrubber.player.playing
        triggeredOnStart: true
        onTriggered: scrubber.refresh()
    }
    Connections {
        target: scrubber.player
        function onPositionChanged() { scrubber.refresh(); }
        function onMetadataChanged() { scrubber.refresh(); }
    }
    onPlayerChanged: refresh()
    Component.onCompleted: refresh()

    Rectangle {
        id: track
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: dragArea.containsMouse || dragArea.pressed ? scrubber.thickness * 1.75 : scrubber.thickness
        radius: height / 2
        color: Style.alpha(scrubber.textColor, 0.16)
        Behavior on height {
            NumberAnimation {
                duration: Kirigami.Units.shortDuration
            }
        }

        Rectangle {
            height: parent.height
            radius: parent.radius
            width: scrubber.length > 0 ? Math.max(height, parent.width * Math.min(1, scrubber.shown / scrubber.length)) : 0
            color: scrubber.accent
        }
    }

    MouseArea {
        id: dragArea
        anchors.fill: parent
        anchors.topMargin: -4
        anchors.bottomMargin: -4
        enabled: scrubber.seekable
        hoverEnabled: true
        cursorShape: scrubber.seekable ? Qt.PointingHandCursor : Qt.ArrowCursor
        function positionAt(x) {
            return Math.max(0, Math.min(1, x / Math.max(1, width))) * scrubber.length;
        }
        onPressed: mouse => scrubber.dragPosition = positionAt(mouse.x)
        onPositionChanged: mouse => {
            if (pressed) {
                scrubber.dragPosition = positionAt(mouse.x);
            }
        }
        onReleased: mouse => {
            const to = positionAt(mouse.x);
            scrubber.player.setPosition(Math.round(to));
            scrubber.position = to;
        }
    }
}
