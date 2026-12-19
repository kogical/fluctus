// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The widget body, on the desktop and in the panel popup: a surface (Liquid Glass, Frosted or
// the Plasma theme), the look's backdrop (cover tint, blurred cover, pointer light), and the
// card, list or "Nothing playing" placeholder the mode calls for. Switching between them pops
// the new view in with a spring; nothing animates once it settles.
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid

import "Style.js" as Style

Item {
    id: fullView

    required property var sources
    required property bool inPanel

    readonly property var cfg: Plasmoid.configuration
    readonly property var player: sources ? sources.best : null
    readonly property string kind: sources
        ? Plasmoid.viewKind(cfg.mode, sources.count, sources.playingCount)
        : "empty"
    readonly property int look: cfg.look
    readonly property bool dark: Style.isDark(Kirigami.Theme.textColor)
    readonly property color targetAccent: cfg.coverTint && coverPalette.valid && kind === "card"
        ? Style.accentFor(coverPalette.color, dark || look === 1)
        : Kirigami.Theme.highlightColor
    /// Follows targetAccent slowly, so a skip morphs the glass from one cover's colour to the next.
    property color accent: targetAccent
    Behavior on accent {
        ColorAnimation {
            duration: Kirigami.Units.veryLongDuration * 2
            easing.type: Easing.InOutQuad
        }
    }
    /// Ambient puts light text on the darkened cover; the other looks follow the theme.
    readonly property color textColor: look === 1 && kind === "card" && player && player.artUrl.toString().length > 0
        ? "#ffffff"
        : Kirigami.Theme.textColor
    readonly property real radius: cfg.cornerRadius
    readonly property real padding: inPanel ? Kirigami.Units.largeSpacing * 1.5
        : Math.round(Math.max(Kirigami.Units.largeSpacing, Math.min(width, height) * 0.06))

    // Popup: a card-sized window, or as tall as the list needs.
    readonly property real popupWidth: Kirigami.Units.gridUnit * 20
    Layout.minimumWidth: inPanel ? popupWidth : Kirigami.Units.gridUnit * 6
    Layout.minimumHeight: inPanel ? Kirigami.Units.gridUnit * 8 : Kirigami.Units.gridUnit * 4
    Layout.preferredWidth: inPanel ? popupWidth : Kirigami.Units.gridUnit * 15
    Layout.preferredHeight: {
        if (!inPanel) {
            return Kirigami.Units.gridUnit * 24;
        }
        if (kind === "list" && content.item && content.item.contentHeight !== undefined) {
            return Math.min(Kirigami.Units.gridUnit * 28, Math.max(Kirigami.Units.gridUnit * 8, content.item.contentHeight + padding * 2));
        }
        return Kirigami.Units.gridUnit * 26;
    }

    property point lastPointer: Qt.point(width / 2, height / 2)

    CoverPalette {
        id: coverPalette
        source: fullView.player ? fullView.player.artUrl : ""
    }

    // Passive ancestor HoverHandler (same pattern as Fluctus Dock): feeds the glass backlight and
    // the Liquid look's light without blocking hover on the controls.
    HoverHandler {
        id: pointerHover
        blocking: false
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
        onPointChanged: {
            if (hovered) {
                fullView.lastPointer = point.position;
            }
        }
    }

    WidgetSurface {
        id: surface
        anchors.fill: parent
        material: fullView.cfg.surfaceMaterial
        glassProfile: fullView.cfg.glassProfile
        radius: fullView.radius
        windowType: fullView.inPanel ? "popup" : "desktop"
        externalPointer: true
        pointerPos: fullView.lastPointer
        pointerHovered: pointerHover.hovered
    }

    LookBackdrop {
        anchors.fill: parent
        look: fullView.look
        radius: fullView.inPanel ? 0 : Math.min(fullView.radius, Math.min(width, height) / 2)
        accent: fullView.accent
        tint: fullView.cfg.coverTint && coverPalette.valid && fullView.kind === "card"
        artUrl: fullView.kind === "card" && fullView.player ? fullView.player.artUrl : ""
        pointer: fullView.lastPointer
        pointerActive: pointerHover.hovered && surface.effective !== "liquid"
        dark: fullView.dark
    }

    Item {
        id: stage
        anchors.fill: parent
        anchors.margins: fullView.padding
        transformOrigin: Item.Center

        Loader {
            id: content
            anchors.fill: parent
            sourceComponent: fullView.kind === "card" ? cardComponent
                : (fullView.kind === "list" ? listComponent : emptyComponent)
            onLoaded: pop.restart()
        }

        ParallelAnimation {
            id: pop
            NumberAnimation {
                target: stage
                property: "scale"
                from: 0.94
                to: 1
                duration: Kirigami.Units.longDuration * 1.6
                easing.type: Easing.OutBack
                easing.overshoot: 1.4
            }
            NumberAnimation {
                target: stage
                property: "opacity"
                from: 0
                to: 1
                duration: Kirigami.Units.longDuration
                easing.type: Easing.OutCubic
            }
        }
    }

    Component {
        id: cardComponent
        MediaCard {
            sources: fullView.sources
            player: fullView.player
            look: fullView.look
            accent: fullView.accent
            textColor: fullView.textColor
            spacing: Math.round(Kirigami.Units.smallSpacing * 1.5)
            pointer: Qt.point(fullView.lastPointer.x - fullView.padding, fullView.lastPointer.y - fullView.padding)
            pointerHovered: pointerHover.hovered
            onShapeChanged: pop.restart()
        }
    }

    Component {
        id: listComponent
        SourceList {
            sources: fullView.sources
            accent: fullView.accent
            textColor: fullView.textColor
            look: fullView.look
        }
    }

    Component {
        id: emptyComponent
        EmptyCard {
            textColor: fullView.textColor
            look: fullView.look
        }
    }
}
