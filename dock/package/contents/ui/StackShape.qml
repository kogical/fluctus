// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Shapes

// A square with adjustable corners, drawn in this item's (square) bounds. Each corner is one
// cubic curve that starts `cornerSize` of the side away from the corner; `cornerCurve` is how
// far its control points reach towards the corner (0.55 is close to a circle, higher is a
// squarer, smoother "squircle" corner). Shared by the stack tile and its settings editor.
Shape {
    id: shape

    property real cornerSize: 0.28
    property real cornerCurve: 0.62
    property color fillColor: "transparent"
    property color strokeColor: "transparent"
    property real strokeWidth: 1

    readonly property real side: Math.min(width, height)
    readonly property real e: Math.max(0, Math.min(0.5, cornerSize)) * side
    readonly property real k: e * Math.max(0, Math.min(1, cornerCurve))
    readonly property real s: side

    preferredRendererType: Shape.CurveRenderer

    ShapePath {
        fillColor: shape.fillColor
        strokeColor: shape.strokeColor
        strokeWidth: shape.strokeWidth

        startX: shape.e
        startY: 0
        PathLine { x: shape.s - shape.e; y: 0 }
        PathCubic {
            control1X: shape.s - shape.e + shape.k; control1Y: 0
            control2X: shape.s; control2Y: shape.e - shape.k
            x: shape.s; y: shape.e
        }
        PathLine { x: shape.s; y: shape.s - shape.e }
        PathCubic {
            control1X: shape.s; control1Y: shape.s - shape.e + shape.k
            control2X: shape.s - shape.e + shape.k; control2Y: shape.s
            x: shape.s - shape.e; y: shape.s
        }
        PathLine { x: shape.e; y: shape.s }
        PathCubic {
            control1X: shape.e - shape.k; control1Y: shape.s
            control2X: 0; control2Y: shape.s - shape.e + shape.k
            x: 0; y: shape.s - shape.e
        }
        PathLine { x: 0; y: shape.e }
        PathCubic {
            control1X: 0; control1Y: shape.e - shape.k
            control2X: shape.e - shape.k; control2Y: 0
            x: shape.e; y: 0
        }
    }
}
