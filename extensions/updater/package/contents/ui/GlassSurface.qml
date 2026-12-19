// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Shared Liquid Glass surface driven by Kogical.FluctusGlass and Kogical.LiquidGlass:
//   - On the desktop (DesktopView), samples the live wallpaper item in real backdrop mode.
//   - In floating popups / standalone windows, requests compositor Fluctus Glass via GlassArea.
import QtQuick
import QtQuick.Window
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid
import Kogical.FluctusGlass
import Kogical.LiquidGlass

Item {
    id: surface

    property bool glassEnabled: true
    property string glassProfile: '{"preset":"global"}'
    property real radius: 22
    property string windowType: ""
    property bool externalPointer: false
    property point pointerPos: Qt.point(width / 2, height / 2)
    property bool pointerHovered: false
    property bool shimmerActive: false
    property color shimmerColor: "#64d2ff"
    property color rippleColor: "#4cd964"
    property int shimmerDuration: 2400
    property int rippleDuration: 2500
    property point _internalLastPointer: Qt.point(width / 2, height / 2)

    function triggerRipple(originPoint) {
        const orig = originPoint !== undefined ? originPoint : Qt.point(0.5, 0.5);
        if (useInSceneBackdrop || !glassArea.active) {
            liquidGlass.triggerRipple(orig);
        } else {
            glassArea.triggerRipple(orig);
        }
    }

    readonly property bool isDesktopSurface: windowType === "desktop"
    readonly property Item wallpaperBackdrop: {
        if (!isDesktopSurface) {
            return null;
        }
        const containment = Plasmoid.containment;
        if (!containment) {
            return null;
        }
        const wp = containment.wallpaperGraphicsObject;
        if (!wp || wp.Window.window !== surface.Window.window) {
            return null;
        }
        return wp;
    }
    readonly property bool useInSceneBackdrop: wallpaperBackdrop !== null
    readonly property bool compositorActive: !useInSceneBackdrop && glassArea.active
    readonly property bool inEditMode: Boolean(
        Plasmoid.containment && Plasmoid.containment.corona && Plasmoid.containment.corona.editMode
    )
    readonly property bool isDarkTheme: {
        const c = Kirigami.Theme.backgroundColor;
        return (0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b) < 0.5;
    }

    property int _backdropRevision: 0

    GlassProfile {
        id: profileModel
        Component.onCompleted: loadJson(surface.glassProfile)
    }

    onGlassProfileChanged: profileModel.loadJson(glassProfile)
    onWidthChanged: _backdropRevision++
    onHeightChanged: _backdropRevision++
    onXChanged: _backdropRevision++
    onYChanged: _backdropRevision++
    Window.onWindowChanged: _backdropRevision++

    Timer {
        interval: 33
        repeat: true
        running: surface.useInSceneBackdrop && surface.inEditMode && surface.visible
        onTriggered: surface._backdropRevision++
    }

    onInEditModeChanged: {
        if (!inEditMode && useInSceneBackdrop) {
            settleTimer.restart();
        }
    }
    Timer {
        id: settleTimer
        interval: 120
        repeat: false
        onTriggered: surface._backdropRevision++
    }

    HoverHandler {
        id: hoverHandler
        blocking: false
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
        enabled: !surface.externalPointer && surface.glassEnabled && profileModel.pointerEffects && !surface.compositorActive
        onPointChanged: {
            if (hovered) {
                surface._internalLastPointer = point.position;
            }
        }
    }

    GlassArea {
        id: glassArea
        anchors.fill: parent
        glassEnabled: surface.glassEnabled
            && !surface.useInSceneBackdrop
            && surface.visible
            && width > 0
            && height > 0
        radius: Math.min(surface.radius, Math.min(width, height) * 0.5)
        profile: surface.glassProfile
        windowType: surface.windowType
        shimmerActive: surface.shimmerActive
        shimmerColor: surface.shimmerColor
        rippleColor: surface.rippleColor
        shimmerDuration: surface.shimmerDuration
        rippleDuration: surface.rippleDuration
    }

    LiquidGlass {
        id: liquidGlass
        anchors.fill: parent
        visible: surface.glassEnabled
            && (surface.useInSceneBackdrop || !glassArea.active)
            && profileModel.mode !== "none"
            && width > 0
            && height > 0
        backdrop: surface.useInSceneBackdrop ? surface.wallpaperBackdrop : null
        backdropRevision: surface._backdropRevision
        material: profileModel.mode === "plain" ? "frosted"
            : (profileModel.preset === "crystal" ? "crystal" : "liquid")
        dark: surface.isDarkTheme
        radius: Math.min(surface.radius, Math.min(width, height) * 0.5)
        intensity: profileModel.intensity
        refraction: profileModel.mode === "plain" ? 0 : profileModel.refraction
        magnify: profileModel.mode === "plain" ? 0 : profileModel.magnify
        dispersion: profileModel.mode === "plain" ? 0 : profileModel.dispersion
        frost: profileModel.frost
        saturation: profileModel.saturation
        brightness: profileModel.brightness
        tint: profileModel.tintStrength > 0.001 ? profileModel.tintColor : Kirigami.Theme.backgroundColor
        tintAlpha: profileModel.tintStrength > 0.001 ? profileModel.tintStrength : (surface.isDarkTheme ? 0.16 : 0.24)
        highlight: profileModel.mode === "plain" ? 0.18 : profileModel.highlight
        sheen: profileModel.mode === "plain" ? 0.02 : profileModel.sheen
        edgeShade: profileModel.mode === "plain" ? 0.0 : profileModel.edgeShade
        bezel: Math.min(profileModel.bezel, Math.min(width, height) * 0.45)
        pointer: surface.externalPointer ? surface.pointerPos : surface._internalLastPointer
        pointerStrength: (profileModel.pointerEffects
            && (surface.externalPointer ? surface.pointerHovered : hoverHandler.hovered)) ? 1.0 : 0.0
        shimmerActive: surface.shimmerActive
        shimmerColor: surface.shimmerColor
        rippleColor: surface.rippleColor
        shimmerDuration: surface.shimmerDuration
        rippleDuration: surface.rippleDuration

        Behavior on pointerStrength {
            NumberAnimation {
                duration: 220
                easing.type: Easing.OutCubic
            }
        }
    }
}
