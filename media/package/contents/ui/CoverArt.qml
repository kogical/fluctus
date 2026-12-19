// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// A rounded cover with a soft shadow, or the app's icon on a tinted tile when there is no cover.
// In the Liquid look it tilts a little towards the pointer.
import QtQuick
import org.kde.kirigami as Kirigami

import "Style.js" as Style

Item {
    id: cover

    property url source
    property string fallbackIcon: "media-album-cover"
    property color accent: Kirigami.Theme.highlightColor
    property color textColor: Kirigami.Theme.textColor
    property int look: 0
    property real radius: look === 2 ? Math.max(4, width * 0.04) : Math.max(6, width * 0.08)
    /// Pointer position in this item's coordinates, for the tilt.
    property point pointer: Qt.point(width / 2, height / 2)
    property bool tilt: false

    readonly property bool hasArt: image.status === Image.Ready

    Kirigami.ShadowedTexture {
        id: frame
        anchors.fill: parent
        radius: cover.radius
        color: "transparent"
        shadow.size: cover.look === 2 ? 0 : Math.round(cover.width * 0.06)
        shadow.yOffset: cover.look === 2 ? 0 : Math.round(cover.width * 0.025)
        shadow.color: Qt.rgba(0, 0, 0, 0.35)
        source: cover.hasArt ? image : null

        transform: [
            Rotation {
                origin.x: frame.width / 2
                origin.y: frame.height / 2
                axis { x: 1; y: 0; z: 0 }
                angle: cover.tilt ? -((cover.pointer.y - cover.height / 2) / Math.max(1, cover.height)) * 8 : 0
                Behavior on angle {
                    NumberAnimation {
                        duration: Kirigami.Units.shortDuration
                        easing.type: Easing.OutCubic
                    }
                }
            },
            Rotation {
                origin.x: frame.width / 2
                origin.y: frame.height / 2
                axis { x: 0; y: 1; z: 0 }
                angle: cover.tilt ? ((cover.pointer.x - cover.width / 2) / Math.max(1, cover.width)) * 8 : 0
                Behavior on angle {
                    NumberAnimation {
                        duration: Kirigami.Units.shortDuration
                        easing.type: Easing.OutCubic
                    }
                }
            }
        ]
    }

    Image {
        id: image
        anchors.fill: parent
        visible: false
        source: cover.source
        sourceSize: Qt.size(512, 512)
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        cache: true
    }

    // No cover (yet): the app's icon on a tile.
    Rectangle {
        anchors.fill: parent
        visible: !cover.hasArt
        radius: cover.radius
        color: Style.alpha(cover.accent, 0.18)
        border.width: 1
        border.color: Style.alpha(cover.textColor, 0.10)

        Kirigami.Icon {
            anchors.centerIn: parent
            width: Math.round(parent.width * 0.42)
            height: width
            source: cover.fallbackIcon
            fallback: "media-album-cover"
            color: cover.textColor
            opacity: 0.8
        }
    }
}
