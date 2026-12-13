// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Picks the widget's surface:
//   - Liquid Glass when chosen and Fluctus Glass is running (GlassSurface.qml);
//   - Frosted glass fallback otherwise (FrostedSurface.qml, built into the widget);
//   - Nothing for "Plasma theme", where Plasma draws its own card background.
import QtQuick
import org.kde.plasma.plasmoid

Item {
    id: surface

    /// 0 = Liquid Glass (Frosted until Fluctus Glass runs), 1 = Frosted, 2 = Plasma theme.
    property int material: 0
    property string glassProfile: '{"preset":"global"}'
    property real radius: 22
    property string windowType: "desktop"
    property bool externalPointer: false
    property point pointerPos: Qt.point(width / 2, height / 2)
    property bool pointerHovered: false
    property bool shimmerActive: false
    property color shimmerColor: "#64d2ff"
    property color rippleColor: "#4cd964"
    property int shimmerDuration: 2400
    property int rippleDuration: 2500

    readonly property bool liquidRequested: material === 0 && Plasmoid.glassEffectState === 2
    readonly property bool liquidShown: liquidRequested && liquidLoader.status === Loader.Ready
    readonly property string effective: material === 2 ? "plasma" : (liquidShown ? "liquid" : "frosted")

    function triggerRipple(originPoint) {
        if (liquidLoader.item && liquidLoader.item.triggerRipple) {
            liquidLoader.item.triggerRipple(originPoint);
        } else if (frostedLoader.item && frostedLoader.item.triggerRipple) {
            frostedLoader.item.triggerRipple(originPoint);
        }
    }

    Loader {
        id: liquidLoader
        anchors.fill: parent
        active: surface.liquidRequested
        source: "GlassSurface.qml"
        onLoaded: {
            item.glassProfile = Qt.binding(() => surface.glassProfile);
            item.radius = Qt.binding(() => surface.radius);
            item.windowType = Qt.binding(() => surface.windowType);
            item.externalPointer = Qt.binding(() => surface.externalPointer);
            item.pointerPos = Qt.binding(() => surface.pointerPos);
            item.pointerHovered = Qt.binding(() => surface.pointerHovered);
            item.shimmerActive = Qt.binding(() => surface.shimmerActive);
            item.shimmerColor = Qt.binding(() => surface.shimmerColor);
            item.rippleColor = Qt.binding(() => surface.rippleColor);
            item.shimmerDuration = Qt.binding(() => surface.shimmerDuration);
            item.rippleDuration = Qt.binding(() => surface.rippleDuration);
        }
    }

    Loader {
        id: frostedLoader
        anchors.fill: parent
        active: surface.effective === "frosted"
        sourceComponent: FrostedSurface {
            radius: surface.radius
            windowType: surface.windowType
            shimmerActive: surface.shimmerActive
            shimmerColor: surface.shimmerColor
            rippleColor: surface.rippleColor
            shimmerDuration: surface.shimmerDuration
            rippleDuration: surface.rippleDuration
        }
    }
}
