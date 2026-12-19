// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Crisp vector horizontal battery capsule that scales cleanly down to tiny 20px panels
// and up to 4K HiDPI displays without blurry raster scaling.
import QtQuick
import QtQuick.Shapes
import org.kde.kirigami as Kirigami

import "Style.js" as Style

Item {
    id: capsule

    property real percentage: 0
    property bool hasPercentage: true
    property bool charging: false
    property string severity: "normal"
    /// 0 = health colors, 1 = theme with alerts, 2 = monochrome
    property int colorStyle: 0
    property bool showChargingBolt: false

    readonly property bool dark: Style.isDark(Kirigami.Theme.textColor)
    readonly property real clampedPct: hasPercentage ? Math.max(0, Math.min(100, percentage)) : 0
    readonly property color fillColor: Style.panelColor(severity, colorStyle, Kirigami.Theme.textColor, dark)

    readonly property real bodyHeight: Math.max(10, Math.round(height * 0.72))
    readonly property real nubWidth: Math.max(2, Math.round(bodyHeight * 0.14))
    readonly property real nubGap: Math.max(1, Math.round(bodyHeight * 0.08))
    readonly property real bodyWidth: Math.max(14, width - nubWidth - nubGap)
    readonly property real stroke: Math.max(1, Math.round(bodyHeight * 0.11))

    property bool _ready: false
    Component.onCompleted: _ready = true

    implicitWidth: Math.round(height * 1.65)
    implicitHeight: 16

    Rectangle {
        id: body
        x: 0
        anchors.verticalCenter: parent.verticalCenter
        width: capsule.bodyWidth
        height: capsule.bodyHeight
        radius: Math.max(2, Math.round(height * 0.28))
        color: "transparent"
        border.width: capsule.stroke
        border.color: Qt.rgba(
            Kirigami.Theme.textColor.r,
            Kirigami.Theme.textColor.g,
            Kirigami.Theme.textColor.b,
            capsule.hasPercentage ? 0.85 : 0.40
        )

        Rectangle {
            id: fillBar
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.margins: capsule.stroke + Math.max(1, Math.round(body.height * 0.08))
            width: Math.max(
                capsule.clampedPct > 0 ? 2 : 0,
                Math.round((parent.width - anchors.margins * 2) * (capsule.clampedPct / 100.0))
            )
            radius: Math.max(1, parent.radius - capsule.stroke)
            color: capsule.fillColor
            visible: capsule.hasPercentage

            Behavior on width {
                enabled: capsule._ready
                NumberAnimation {
                    duration: Kirigami.Units.shortDuration
                    easing.type: Easing.OutCubic
                }
            }
        }
    }

    // Positive terminal nub
    Rectangle {
        x: body.width + capsule.nubGap
        anchors.verticalCenter: parent.verticalCenter
        width: capsule.nubWidth
        height: Math.max(4, Math.round(body.height * 0.42))
        radius: Math.max(1, width * 0.5)
        color: Qt.rgba(
            Kirigami.Theme.textColor.r,
            Kirigami.Theme.textColor.g,
            Kirigami.Theme.textColor.b,
            capsule.hasPercentage ? 0.72 : 0.35
        )
    }

    // Optional charging bolt centered on the battery body
    Shape {
        id: boltShape
        visible: capsule.charging && capsule.showChargingBolt
        width: Math.max(6, Math.round(body.height * 0.65))
        height: Math.max(8, Math.round(body.height * 0.92))
        x: Math.round((body.width - width) * 0.5)
        y: Math.round((capsule.height - height) * 0.5)
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: Style.alpha(Kirigami.Theme.backgroundColor, 0.75)
            strokeWidth: 1.0
            fillColor: Kirigami.Theme.textColor
            scale: Qt.size(boltShape.width, boltShape.height)
            startX: 0.62; startY: 0.0
            PathLine { x: 0.05; y: 0.58 }
            PathLine { x: 0.46; y: 0.58 }
            PathLine { x: 0.36; y: 1.0 }
            PathLine { x: 0.95; y: 0.40 }
            PathLine { x: 0.54; y: 0.40 }
            PathLine { x: 0.62; y: 0.0 }
        }
    }
}
