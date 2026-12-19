// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Previous, play/pause and next. Play/pause is the big one: a filled disc of the accent colour
// in Liquid and Ambient, a plain icon in Minimal.
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

import "Style.js" as Style

RowLayout {
    id: controls

    property var player: null
    property var sources: null
    property color accent: Kirigami.Theme.highlightColor
    property color textColor: Kirigami.Theme.textColor
    property int look: 0
    property real buttonSize: Kirigami.Units.iconSizes.medium
    property bool showSkip: true

    spacing: Math.round(buttonSize * 0.35)

    component RoundButton: Item {
        id: button
        property string iconName
        property real size: controls.buttonSize
        property bool filled: false
        property bool buttonEnabled: true
        signal clicked()

        Layout.preferredWidth: size
        Layout.preferredHeight: size
        Layout.alignment: Qt.AlignVCenter
        opacity: buttonEnabled ? 1 : 0.35

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            visible: button.filled || mouse.containsMouse
            color: button.filled
                ? (mouse.pressed ? Qt.darker(controls.accent, 1.15) : controls.accent)
                : Style.alpha(controls.textColor, mouse.pressed ? 0.16 : 0.08)
            scale: mouse.pressed ? 0.94 : 1
            Behavior on scale {
                NumberAnimation {
                    duration: Kirigami.Units.shortDuration
                }
            }
        }

        Kirigami.Icon {
            anchors.centerIn: parent
            width: Math.round(button.size * (button.filled ? 0.5 : 0.62))
            height: width
            source: button.iconName
            isMask: true
            color: button.filled
                ? (Style.luminance(controls.accent) > 0.6 ? "#000000" : "#ffffff")
                : controls.textColor
        }

        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: button.buttonEnabled
            cursorShape: Qt.PointingHandCursor
            onClicked: button.clicked()
        }
    }

    function touch() {
        if (sources) {
            sources.touch(player);
        }
    }

    RoundButton {
        visible: controls.showSkip
        iconName: "media-skip-backward"
        buttonEnabled: controls.player !== null && controls.player.canGoPrevious
        onClicked: {
            controls.player.previous();
            controls.touch();
        }
    }

    RoundButton {
        size: controls.look === 2 ? controls.buttonSize : Math.round(controls.buttonSize * 1.4)
        filled: controls.look !== 2
        iconName: controls.player && controls.player.playing ? "media-playback-pause" : "media-playback-start"
        buttonEnabled: controls.player !== null && (controls.player.playing ? controls.player.canPause : controls.player.canPlay)
        onClicked: {
            controls.player.playPause();
            controls.touch();
        }
    }

    RoundButton {
        visible: controls.showSkip
        iconName: "media-skip-forward"
        buttonEnabled: controls.player !== null && controls.player.canGoNext
        onClicked: {
            controls.player.next();
            controls.touch();
        }
    }
}
