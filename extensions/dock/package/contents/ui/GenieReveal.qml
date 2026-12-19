// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick

// A "genie" warp of `sourceItem`: at `progress` 1 the item shows as it is; towards 0 it pinches
// into a `targetBreadth`-wide opening on the dock's side and is drawn into it. The item is cut
// into strips that are squeezed and moved one by one (the strips closest to the dock first), so
// it needs no custom shaders. While fully open nothing extra is drawn and the item shows as is.
Item {
    id: genie

    property Item sourceItem: null
    property real progress: 1
    /// The dock's screen edge: 0 bottom, 1 top, 2 left, 3 right.
    property int edge: 0
    property real targetBreadth: 48
    property int strips: 40

    readonly property bool active: sourceItem !== null && progress < 0.999
    readonly property bool alongY: edge === 0 || edge === 1
    readonly property bool dockAtEnd: edge === 0 || edge === 3
    readonly property real len: alongY ? height : width
    readonly property real span: alongY ? width : height
    readonly property real t: 1 - Math.max(0, Math.min(1, progress))
    // How far the whole shape has been drawn into the dock (starts once the pinch is under way).
    readonly property real travel: ease(t * 1.7 - 0.7)

    function ease(v) {
        const x = Math.max(0, Math.min(1, v));
        return x * x * (3 - 2 * x);
    }

    Repeater {
        model: genie.active ? genie.strips : 0

        // One slice of the item, rendered straight from it and stretched into place.
        delegate: ShaderEffectSource {
            id: strip
            required property int index

            readonly property real stripLen: genie.len / genie.strips
            readonly property real from: index * stripLen
            // 1 for the strip at the dock, 0 for the one farthest from it.
            readonly property real nearDock: genie.dockAtEnd ? (from + stripLen / 2) / genie.len
                                                             : 1 - (from + stripLen / 2) / genie.len
            readonly property real pinch: genie.ease(genie.t * 1.7 - (1 - nearDock) * 0.7)
            readonly property real breadth: genie.span + (genie.targetBreadth - genie.span) * pinch
            readonly property real keep: 1 - genie.travel
            readonly property real start: genie.dockAtEnd ? from * keep + genie.travel * genie.len : from * keep

            sourceItem: genie.sourceItem
            hideSource: true
            sourceRect: genie.alongY ? Qt.rect(0, from, genie.span, stripLen) : Qt.rect(from, 0, stripLen, genie.span)
            // Half a pixel of overlap hides seams between neighbouring strips.
            x: genie.alongY ? (genie.span - breadth) / 2 : start
            y: genie.alongY ? start : (genie.span - breadth) / 2
            width: genie.alongY ? breadth : stripLen * keep + 0.5
            height: genie.alongY ? stripLen * keep + 0.5 : breadth
        }
    }
}
