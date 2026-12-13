// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import org.kde.kirigami as Kirigami
import Kogical.FluctusGlass
import Kogical.LiquidGlass

// Shared compositor Liquid Glass surface tuned for floating hover/group popup cards.
// Scales the dock's glass parameters down to card-appropriate bezel, refraction, and
// magnification so the glass accurately refracts what sits directly behind the popup
// instead of pulling distant pixels across the bezel.
Item {
    id: backdrop

    property bool glassEnabled: false
    property var glassParameters: ({})
    property real cornerRadius: 16
    property string windowType: "tooltip"
    property bool shimmerActive: false
    property color shimmerColor: "#ffffff"
    property int shimmerDuration: 2400
    property color rippleColor: "#ffffff"
    property int rippleDuration: 925
    property bool darkTheme: (0.2126 * Kirigami.Theme.backgroundColor.r
        + 0.7152 * Kirigami.Theme.backgroundColor.g
        + 0.0722 * Kirigami.Theme.backgroundColor.b) < 0.5

    property bool _hadRippleSinceShow: false

    readonly property bool available: Boolean(glassAreaLoader.item && glassAreaLoader.item.available)
    readonly property bool active: Boolean(glassAreaLoader.item && glassAreaLoader.item.active)

    readonly property real effectiveRadius: Math.min(cornerRadius, Math.min(width, height) * 0.5)
    // Tight bezel and calibrated refraction/magnification keep background content aligned
    // right behind the card (preventing tall popups from pulling distant wallpaper into the rim).
    readonly property real effectiveBezel: Math.min(
        26.0,
        Math.max(12.0, Math.min(width, height) * 0.22)
    )
    readonly property real effectiveIntensity: Math.min(1.15, Math.max(0.45, Number(glassParameters.intensity ?? 1.0) * 0.85))
    readonly property real effectiveRefraction: Math.min(24.0, Math.max(10.0, Number(glassParameters.refraction ?? 32.0) * 0.38))
    readonly property real effectiveMagnify: Math.min(0.08, Math.max(0.02, Number(glassParameters.magnify ?? 0.12) * 0.22))
    readonly property real effectiveDispersion: Math.min(0.32, Math.max(0.10, Number(glassParameters.dispersion ?? 0.40) * 0.42))
    readonly property real effectiveFrost: Math.min(0.38, Math.max(0.16, Number(glassParameters.frost ?? 0.22) * 1.15))

    readonly property color resolvedTint: {
        const raw = backdrop.glassParameters.tint !== undefined
            ? Qt.color(backdrop.glassParameters.tint)
            : Kirigami.Theme.backgroundColor;
        const clampedAlpha = Math.min(0.28, Math.max(0.08, raw.a));
        return Qt.rgba(raw.r, raw.g, raw.b, clampedAlpha);
    }

    function triggerRipple(originPoint) {
        if (backdrop.glassEnabled && glassAreaLoader.item && glassAreaLoader.item.active) {
            _hadRippleSinceShow = true;
            glassAreaLoader.item.triggerRipple(originPoint !== undefined ? originPoint : Qt.point(0.5, 0.5));
        }
    }

    // Recycle GlassArea after a popup closes following a ripple so its sequence counter starts
    // fresh at 0 on the next open (even if the installed GlassArea plugin is older).
    onGlassEnabledChanged: {
        if (!glassEnabled && _hadRippleSinceShow) {
            _hadRippleSinceShow = false;
            glassAreaLoader.active = false;
        } else if (glassEnabled && !glassAreaLoader.active) {
            glassAreaLoader.active = true;
        }
    }

    Loader {
        id: glassAreaLoader
        anchors.fill: parent
        active: true
        sourceComponent: GlassArea {
            anchors.fill: parent
            glassEnabled: backdrop.glassEnabled && backdrop.visible && width > 0 && height > 0
            windowType: backdrop.windowType
            radius: backdrop.effectiveRadius
            intensity: backdrop.effectiveIntensity
            tint: backdrop.resolvedTint
            bezel: backdrop.effectiveBezel
            refraction: backdrop.effectiveRefraction
            magnify: backdrop.effectiveMagnify
            dispersion: backdrop.effectiveDispersion
            frost: backdrop.effectiveFrost
            saturation: Math.max(1.22, Number(backdrop.glassParameters.saturation ?? 1.28))
            brightness: Math.max(1.03, Number(backdrop.glassParameters.brightness ?? 1.04))
            edgeShade: 0.0
            grain: Number(backdrop.glassParameters.grain ?? 0.0)
            highlight: Math.min(0.95, Math.max(0.55, Number(backdrop.glassParameters.highlight ?? 0.85)))
            highlightWidth: 1.5
            sheen: 0.04
            lightAngle: Number(backdrop.glassParameters.lightAngle ?? -128.0)
            innerBorder: backdrop.darkTheme ? Qt.rgba(1.0, 1.0, 1.0, 0.14) : Qt.rgba(1.0, 1.0, 1.0, 0.38)
            outerBorder: Qt.rgba(0.0, 0.0, 0.0, backdrop.darkTheme ? 0.32 : 0.12)
            borderWidth: 1.0
            shadowColor: backdrop.glassParameters.shadowColor !== undefined
                ? backdrop.glassParameters.shadowColor
                : Qt.rgba(0.0, 0.0, 0.0, 0.16)
            shadowBlur: 28.0
            shadowOffsetX: 0.0
            shadowOffsetY: 6.0
            pointerLight: Number(backdrop.glassParameters.pointerLight ?? 0.85)
            pointerBulge: 3.0
            shimmerActive: backdrop.shimmerActive
            shimmerColor: backdrop.shimmerColor
            shimmerDuration: backdrop.shimmerDuration
            rippleColor: backdrop.rippleColor
            rippleDuration: backdrop.rippleDuration
        }
    }

    // Smooth fallback overlay shown while compositor registration settles (avoids clear flash).
    LiquidGlass {
        anchors.fill: parent
        visible: backdrop.glassEnabled && !backdrop.active && width > 0 && height > 0
        material: "liquid"
        dark: backdrop.darkTheme
        radius: backdrop.effectiveRadius
        intensity: backdrop.effectiveIntensity
        bezel: backdrop.effectiveBezel
        frost: backdrop.effectiveFrost
        tint: Kirigami.Theme.backgroundColor
        tintAlpha: backdrop.darkTheme ? 0.32 : 0.40
    }
}
