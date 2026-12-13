// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Frosted glass fallback: samples the desktop wallpaper in-scene, or renders a translucent card
// in standalone windows when no wallpaper backdrop is present.
import QtQuick
import QtQuick.Window
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid
import Kogical.LiquidGlass

import "Style.js" as Style

Item {
    id: surface

    property real radius: 22
    property string windowType: "desktop"
    property bool shimmerActive: false
    property color shimmerColor: "#64d2ff"
    property color rippleColor: "#4cd964"
    property int shimmerDuration: 2400
    property int rippleDuration: 2500

    function triggerRipple(originPoint) {
        frostedGlass.triggerRipple(originPoint);
    }

    readonly property bool dark: !Style.isDark(Kirigami.Theme.backgroundColor)
    readonly property Item wallpaperBackdrop: {
        if (windowType !== "desktop") {
            return null;
        }
        const containment = Plasmoid.containment;
        const wp = containment ? containment.wallpaperGraphicsObject : null;
        return wp && wp.Window.window === surface.Window.window ? wp : null;
    }
    readonly property bool inEditMode: Boolean(
        Plasmoid.containment && Plasmoid.containment.corona && Plasmoid.containment.corona.editMode
    )

    property int _backdropRevision: 0
    onWidthChanged: _backdropRevision++
    onHeightChanged: _backdropRevision++
    onXChanged: _backdropRevision++
    onYChanged: _backdropRevision++
    Window.onWindowChanged: _backdropRevision++

    Timer {
        interval: 33
        repeat: true
        running: surface.wallpaperBackdrop !== null && surface.inEditMode && surface.visible
        onTriggered: surface._backdropRevision++
    }

    LiquidGlass {
        id: frostedGlass
        anchors.fill: parent
        visible: surface.windowType === "desktop" && surface.wallpaperBackdrop !== null
        material: "frosted"
        dark: surface.dark
        radius: Math.min(surface.radius, Math.min(width, height) / 2)
        backdrop: surface.wallpaperBackdrop
        backdropRevision: surface._backdropRevision
        shimmerActive: surface.shimmerActive
        shimmerColor: surface.shimmerColor
        rippleColor: surface.rippleColor
        shimmerDuration: surface.shimmerDuration
        rippleDuration: surface.rippleDuration
    }

    Rectangle {
        anchors.fill: parent
        visible: surface.windowType === "desktop" && surface.wallpaperBackdrop === null
        radius: Math.min(surface.radius, Math.min(width, height) / 2)
        color: Style.alpha(Kirigami.Theme.backgroundColor, 0.88)
        border.width: 1
        border.color: Style.alpha(Kirigami.Theme.textColor, 0.14)
    }
}
