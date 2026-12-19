// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import Kogical.FluctusGlass

// Compositor GlassArea wrapper loaded dynamically by PopupGlassBackdrop so the dock
// still loads cleanly when the Kogical.FluctusGlass QML module is not installed.
GlassArea {
    id: area

    property var backdrop: null
    readonly property var params: backdrop && backdrop.glassParameters ? backdrop.glassParameters : ({})

    anchors.fill: parent
    glassEnabled: Boolean(backdrop && backdrop.glassEnabled && backdrop.visible) && width > 0 && height > 0
    windowType: backdrop ? backdrop.windowType : "tooltip"
    radius: backdrop ? backdrop.effectiveRadius : 16
    intensity: backdrop ? backdrop.effectiveIntensity : 1.0
    tint: backdrop ? backdrop.resolvedTint : "transparent"
    bezel: backdrop ? backdrop.effectiveBezel : 16
    refraction: backdrop ? backdrop.effectiveRefraction : 16
    magnify: backdrop ? backdrop.effectiveMagnify : 0.04
    dispersion: backdrop ? backdrop.effectiveDispersion : 0.2
    frost: backdrop ? backdrop.effectiveFrost : 0.25
    saturation: Math.max(1.22, Number(params.saturation ?? 1.28))
    brightness: Math.max(1.03, Number(params.brightness ?? 1.04))
    edgeShade: 0.0
    grain: Number(params.grain ?? 0.0)
    highlight: Math.min(0.95, Math.max(0.55, Number(params.highlight ?? 0.85)))
    highlightWidth: 1.5
    sheen: 0.04
    lightAngle: Number(params.lightAngle ?? -128.0)
    innerBorder: backdrop && backdrop.darkTheme ? Qt.rgba(1.0, 1.0, 1.0, 0.14) : Qt.rgba(1.0, 1.0, 1.0, 0.38)
    outerBorder: Qt.rgba(0.0, 0.0, 0.0, backdrop && backdrop.darkTheme ? 0.32 : 0.12)
    borderWidth: 1.0
    shadowColor: params.shadowColor !== undefined
        ? params.shadowColor
        : Qt.rgba(0.0, 0.0, 0.0, 0.16)
    shadowBlur: 28.0
    shadowOffsetX: 0.0
    shadowOffsetY: 6.0
    pointerLight: Number(params.pointerLight ?? 0.85)
    pointerBulge: 3.0
    shimmerActive: Boolean(backdrop && backdrop.shimmerActive)
    shimmerColor: backdrop ? backdrop.shimmerColor : "#ffffff"
    shimmerDuration: backdrop ? backdrop.shimmerDuration : 2400
    rippleColor: backdrop ? backdrop.rippleColor : "#ffffff"
    rippleDuration: backdrop ? backdrop.rippleDuration : 925
}
