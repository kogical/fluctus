// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Shapes
import org.kde.kirigami as Kirigami

// The dock icon of a stack: a dark see-through continuous-corner square holding the first four
// apps' icons in a 2 x 2 grid, in whole pixels. It is a plain child item; it never sets the
// owning delegate's x, y, width, height or scale. The drop feedback (breathing while a drag is
// over it, bounce when an app was added, shake when refused) animates this item only, and is
// skipped when animations are off.
Item {
    id: tile

    /// Icon names for the 2x2 grid; only the first four are shown.
    property var icons: []
    /// Pointer hover (brighter fill).
    property bool active: false
    /// A drag that could be dropped here is over the tile: breathe.
    property bool dropActive: false

    // False when animations are off. (Kirigami's longer durations never reach 0.)
    readonly property bool animate: Kirigami.Units.veryShortDuration > 0

    // The tile covers 7/8 of the item and each icon file has its own transparent edge, which is
    // what separates the four of them.
    readonly property int side: Math.floor(Math.min(width, height))
    readonly property int cell: Math.max(1, Math.floor(side * 0.875 * 0.42))
    // One pixel wider when needed, so the four icons sit exactly in the middle.
    readonly property int gap: Math.round(cell * 0.04) + Math.abs(side - 2 * cell - Math.round(cell * 0.04)) % 2

    // Each animation owns one property, so none of them can overwrite another's value:
    //   breath: the loop while a droppable drag hovers (breatheAnim)
    //   pop:    the bounce after an app was added (bounceAnim)
    //   nudge.x: the shake after a refusal (shakeAnim)
    //   flash:  a short green (added) or red (refused) tint of the tile
    property real breath: 1
    property real pop: 1
    property real flash: 0
    property color flashColor: "transparent"

    /// An app was added: a clear spring (swell, dip, settle) and a green flash.
    function bounce() {
        stopFeedback();
        if (!animate) {
            return;
        }
        flashColor = Qt.rgba(0.30, 0.85, 0.45, 1);
        bounceAnim.restart();
    }
    /// The drop was refused: a wide side-to-side shake and a red flash. Never scales the tile.
    function shake() {
        stopFeedback();
        if (!animate) {
            return;
        }
        flashColor = Qt.rgba(0.95, 0.30, 0.30, 1);
        shakeAnim.restart();
    }
    function stopFeedback() {
        breatheAnim.stop();
        breath = 1;
        bounceAnim.stop();
        pop = 1;
        shakeAnim.stop();
        nudge.x = 0;
        flash = 0;
    }

    onDropActiveChanged: {
        if (dropActive && animate) {
            breatheAnim.restart();
        } else {
            breatheAnim.stop();
            breath = 1;
        }
    }

    transform: Translate {
        id: nudge
    }
    transformOrigin: Item.Center

    Item {
        id: body
        width: tile.side
        height: tile.side
        anchors.centerIn: parent
        transformOrigin: Item.Center
        scale: tile.breath * tile.pop

        Shape {
            id: outline
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer

            // Own continuous-corner square: straight edges run into corners that start 1.25 r
            // from the corner and are drawn as one cubic each, so the curvature eases in and
            // out (a squircle) instead of the abrupt start of a circular arc. r = 0.225 of the
            // tile. The tile spans 7/8 of the item.
            readonly property real inset: tile.side * 0.0625
            readonly property real span: tile.side - 2 * inset
            readonly property real r: span * 0.225
            readonly property real e: r * 1.25 // where the corner curve begins on each edge
            readonly property real k: e * 0.38 // control-point reach: eases the curvature

            ShapePath {
                // Dark and see-through: the dock's own blurred glass shows through.
                fillColor: Qt.tint(tile.active || tile.dropActive ? Qt.rgba(0.28, 0.28, 0.31, 0.55)
                                                                  : Qt.rgba(0.06, 0.06, 0.08, 0.45),
                                   Qt.rgba(tile.flashColor.r, tile.flashColor.g, tile.flashColor.b, tile.flash * 0.55))
                // A faint 1px edge, so the shape still reads on a dark dock.
                strokeColor: Qt.rgba(1, 1, 1, 0.22)
                strokeWidth: 1

                startX: outline.inset + outline.e
                startY: outline.inset

                PathLine { x: outline.inset + outline.span - outline.e; y: outline.inset }
                PathCubic {
                    control1X: outline.inset + outline.span - outline.e + outline.k
                    control1Y: outline.inset
                    control2X: outline.inset + outline.span
                    control2Y: outline.inset + outline.e - outline.k
                    x: outline.inset + outline.span
                    y: outline.inset + outline.e
                }
                PathLine { x: outline.inset + outline.span; y: outline.inset + outline.span - outline.e }
                PathCubic {
                    control1X: outline.inset + outline.span
                    control1Y: outline.inset + outline.span - outline.e + outline.k
                    control2X: outline.inset + outline.span - outline.e + outline.k
                    control2Y: outline.inset + outline.span
                    x: outline.inset + outline.span - outline.e
                    y: outline.inset + outline.span
                }
                PathLine { x: outline.inset + outline.e; y: outline.inset + outline.span }
                PathCubic {
                    control1X: outline.inset + outline.e - outline.k
                    control1Y: outline.inset + outline.span
                    control2X: outline.inset
                    control2Y: outline.inset + outline.span - outline.e + outline.k
                    x: outline.inset
                    y: outline.inset + outline.span - outline.e
                }
                PathLine { x: outline.inset; y: outline.inset + outline.e }
                PathCubic {
                    control1X: outline.inset
                    control1Y: outline.inset + outline.e - outline.k
                    control2X: outline.inset + outline.e - outline.k
                    control2Y: outline.inset
                    x: outline.inset + outline.e
                    y: outline.inset
                }
            }
        }

        // The four slots keep their places: with fewer apps the rest stay empty.
        Item {
            width: 2 * tile.cell + tile.gap
            height: width
            x: Math.round((body.width - width) / 2)
            y: Math.round((body.height - height) / 2)

            Repeater {
                model: tile.icons

                delegate: Kirigami.Icon {
                    required property int index
                    required property var modelData

                    visible: index < 4
                    x: (index % 2) * (tile.cell + tile.gap)
                    y: Math.floor(index / 2) * (tile.cell + tile.gap)
                    width: tile.cell
                    height: tile.cell
                    source: index < 4 ? modelData : ""
                    // A name the icon theme cannot resolve shows a placeholder, not a gap.
                    fallback: "application-x-executable"
                    // Keep the exact cell size instead of snapping to 8 or 16px.
                    roundToIconSize: false
                    animated: false
                }
            }
        }
    }

    // Breathing, while a droppable drag hovers over the tile.
    SequentialAnimation {
        id: breatheAnim
        loops: Animation.Infinite
        NumberAnimation {
            target: tile
            property: "breath"
            to: 1.08
            duration: Kirigami.Units.veryLongDuration
            easing.type: Easing.InOutSine
        }
        NumberAnimation {
            target: tile
            property: "breath"
            to: 1
            duration: Kirigami.Units.veryLongDuration
            easing.type: Easing.InOutSine
        }
    }

    // Added: a spring (swell, dip below rest, settle) with a green flash. Clearly more than
    // the breathing loop it follows.
    ParallelAnimation {
        id: bounceAnim
        SequentialAnimation {
            NumberAnimation { target: tile; property: "pop"; to: 1.28; duration: Kirigami.Units.shortDuration; easing.type: Easing.OutQuad }
            NumberAnimation { target: tile; property: "pop"; to: 0.9; duration: Kirigami.Units.shortDuration; easing.type: Easing.InOutQuad }
            NumberAnimation { target: tile; property: "pop"; to: 1; duration: Kirigami.Units.longDuration; easing.type: Easing.OutBack }
        }
        SequentialAnimation {
            NumberAnimation { target: tile; property: "flash"; to: 1; duration: Kirigami.Units.shortDuration }
            NumberAnimation { target: tile; property: "flash"; to: 0; duration: Kirigami.Units.veryLongDuration }
        }
    }

    // Refused: a wide side-to-side shake with a red flash; the scale never changes.
    ParallelAnimation {
        id: shakeAnim
        readonly property int step: Math.max(1, Math.round(Kirigami.Units.shortDuration / 2))
        SequentialAnimation {
            NumberAnimation { target: nudge; property: "x"; to: -7; duration: shakeAnim.step }
            NumberAnimation { target: nudge; property: "x"; to: 7; duration: shakeAnim.step }
            NumberAnimation { target: nudge; property: "x"; to: -5; duration: shakeAnim.step }
            NumberAnimation { target: nudge; property: "x"; to: 5; duration: shakeAnim.step }
            NumberAnimation { target: nudge; property: "x"; to: -2; duration: shakeAnim.step }
            NumberAnimation { target: nudge; property: "x"; to: 0; duration: shakeAnim.step }
        }
        SequentialAnimation {
            NumberAnimation { target: tile; property: "flash"; to: 1; duration: shakeAnim.step }
            NumberAnimation { target: tile; property: "flash"; to: 0; duration: Kirigami.Units.veryLongDuration }
        }
    }
}
