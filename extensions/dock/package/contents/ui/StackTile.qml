// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import org.kde.kirigami as Kirigami

// The dock icon of a stack: a dark see-through rounded square (StackShape) holding the first four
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
    /// Corner shape (see StackShape).
    property real cornerSize: 0.28
    property real cornerCurve: 0.62

    /// Length of the drop feedback (breathing period, bounce, shake) in ms; 0 turns it off.
    property int animationMs: 420
    readonly property bool animate: animationMs > 0
    readonly property int shortMs: Math.max(1, Math.round(animationMs * 0.36))
    readonly property int longMs: Math.max(1, Math.round(animationMs * 0.6))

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
    /// The stack was just made: one small, soft swell, with no flash.
    function settle() {
        stopFeedback();
        if (animate) {
            settleAnim.restart();
        }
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
        exhaleAnim.stop();
        breath = 1;
        bounceAnim.stop();
        settleAnim.stop();
        pop = 1;
        shakeAnim.stop();
        nudge.x = 0;
        flash = 0;
    }

    onDropActiveChanged: {
        exhaleAnim.stop();
        breatheAnim.stop();
        if (dropActive && animate) {
            breatheAnim.restart();
        } else if (animate && breath !== 1) {
            exhaleAnim.restart();
        } else {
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

        // The tile spans 7/8 of the item.
        StackShape {
            readonly property real inset: tile.side * 0.0625
            x: inset
            y: inset
            width: tile.side - 2 * inset
            height: width
            cornerSize: tile.cornerSize
            cornerCurve: tile.cornerCurve
            // Dark and see-through: the dock's own blurred glass shows through.
            fillColor: Qt.tint(tile.active || tile.dropActive ? Qt.rgba(0.28, 0.28, 0.31, 0.55)
                                                              : Qt.rgba(0.06, 0.06, 0.08, 0.45),
                               Qt.rgba(tile.flashColor.r, tile.flashColor.g, tile.flashColor.b, tile.flash * 0.55))
            // A faint 1px edge, so the shape still reads on a dark dock.
            strokeColor: Qt.rgba(1, 1, 1, 0.22)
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

    // Breathing, while a droppable drag hovers over the tile: a slow, small swell with a quicker
    // in-breath than out-breath and a short rest at the bottom, like a resting chest. A cycle is
    // four feedback lengths (about 1.7 s by default).
    readonly property int breathMs: Math.max(1, animationMs * 4)
    SequentialAnimation {
        id: breatheAnim
        loops: Animation.Infinite
        NumberAnimation {
            target: tile
            property: "breath"
            to: 1.055
            duration: Math.round(tile.breathMs * 0.4)
            easing.type: Easing.InOutSine
        }
        NumberAnimation {
            target: tile
            property: "breath"
            to: 1
            duration: Math.round(tile.breathMs * 0.5)
            easing.type: Easing.InOutQuad
        }
        PauseAnimation {
            duration: Math.round(tile.breathMs * 0.1)
        }
    }
    // Back to rest without a jump when the drag leaves mid-breath.
    NumberAnimation {
        id: exhaleAnim
        target: tile
        property: "breath"
        to: 1
        duration: tile.shortMs
        easing.type: Easing.OutQuad
    }

    // Added: a spring (swell, dip below rest, settle) with a green flash. Clearly more than
    // the breathing loop it follows.
    ParallelAnimation {
        id: bounceAnim
        SequentialAnimation {
            NumberAnimation { target: tile; property: "pop"; to: 1.28; duration: tile.shortMs; easing.type: Easing.OutQuad }
            NumberAnimation { target: tile; property: "pop"; to: 0.9; duration: tile.shortMs; easing.type: Easing.InOutQuad }
            NumberAnimation { target: tile; property: "pop"; to: 1; duration: tile.longMs; easing.type: Easing.OutBack }
        }
        SequentialAnimation {
            NumberAnimation { target: tile; property: "flash"; to: 1; duration: tile.shortMs }
            NumberAnimation { target: tile; property: "flash"; to: 0; duration: tile.longMs }
        }
    }

    // Just made: the preview is already in place, so this only acknowledges the drop.
    SequentialAnimation {
        id: settleAnim
        NumberAnimation { target: tile; property: "pop"; to: 1.06; duration: tile.shortMs; easing.type: Easing.OutSine }
        NumberAnimation { target: tile; property: "pop"; to: 1; duration: tile.longMs; easing.type: Easing.InOutSine }
    }

    // Refused: a wide side-to-side shake with a red flash; the scale never changes.
    ParallelAnimation {
        id: shakeAnim
        readonly property int step: Math.max(1, Math.round(tile.shortMs / 2))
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
            NumberAnimation { target: tile; property: "flash"; to: 0; duration: tile.longMs }
        }
    }
}
