// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// What each look draws between the surface and the content:
//   - Liquid (0): a wash of the cover's colour, and a soft light that follows the pointer
//     (Liquid Glass brings its own light, so this one only shows on Frosted and Plasma theme);
//   - Ambient (1): the cover itself, blurred and darkened to fill the card;
//   - Minimal (2): a faint flat wash at most.
// Everything here is static unless the pointer moves over the widget.
import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import org.kde.kirigami as Kirigami

import "Style.js" as Style

Item {
    id: backdrop

    property int look: 0
    property real radius: 20
    property color accent: Kirigami.Theme.highlightColor
    property bool tint: true
    property url artUrl
    property point pointer: Qt.point(width / 2, height / 2)
    property bool pointerActive: false
    property bool dark: true

    readonly property bool ambient: look === 1 && artUrl.toString().length > 0

    // ---- Cover colour wash ----
    Rectangle {
        anchors.fill: parent
        radius: backdrop.radius
        opacity: backdrop.tint && !backdrop.ambient ? 1 : 0
        visible: opacity > 0
        Behavior on opacity {
            NumberAnimation {
                duration: Kirigami.Units.veryLongDuration * 2
                easing.type: Easing.InOutQuad
            }
        }
        gradient: Gradient {
            GradientStop {
                position: 0
                color: Style.alpha(backdrop.accent, backdrop.look === 2 ? 0.08 : (backdrop.dark ? 0.30 : 0.22))
            }
            GradientStop {
                position: 1
                color: Style.alpha(backdrop.accent, backdrop.look === 2 ? 0.04 : 0.06)
            }
        }
    }

    // ---- Ambient: the blurred cover ----
    Item {
        anchors.fill: parent
        visible: backdrop.ambient

        Image {
            id: art
            anchors.fill: parent
            source: backdrop.ambient ? backdrop.artUrl : ""
            sourceSize: Qt.size(96, 96)
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            visible: false
        }

        Rectangle {
            id: ambientMask
            anchors.fill: parent
            radius: backdrop.radius
            visible: false
            layer.enabled: true
        }

        MultiEffect {
            anchors.fill: parent
            source: art
            autoPaddingEnabled: false
            blurEnabled: true
            blur: 1.0
            blurMax: 48
            saturation: 0.35
            brightness: -0.08
            maskEnabled: true
            maskSource: ambientMask
            opacity: art.status === Image.Ready ? 1 : 0
            Behavior on opacity {
                NumberAnimation {
                    duration: Kirigami.Units.longDuration
                }
            }
        }

        // Keeps white text readable on any cover.
        Rectangle {
            anchors.fill: parent
            radius: backdrop.radius
            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: Qt.rgba(0, 0, 0, 0.28)
                }
                GradientStop {
                    position: 1
                    color: Qt.rgba(0, 0, 0, 0.5)
                }
            }
        }
    }

    // ---- Liquid: the pointer light ----
    Shape {
        anchors.fill: parent
        visible: backdrop.look === 0 && opacity > 0
        opacity: backdrop.pointerActive ? 1 : 0
        preferredRendererType: Shape.CurveRenderer
        Behavior on opacity {
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.OutCubic
            }
        }

        ShapePath {
            strokeColor: "transparent"
            fillGradient: RadialGradient {
                centerX: backdrop.pointer.x
                centerY: backdrop.pointer.y
                centerRadius: Math.max(backdrop.width, backdrop.height) * 0.55
                focalX: centerX
                focalY: centerY
                GradientStop {
                    position: 0
                    color: Qt.rgba(1, 1, 1, backdrop.dark ? 0.10 : 0.22)
                }
                GradientStop {
                    position: 1
                    color: Qt.rgba(1, 1, 1, 0)
                }
            }
            PathRectangle {
                width: backdrop.width
                height: backdrop.height
                radius: backdrop.radius
            }
        }
    }
}
