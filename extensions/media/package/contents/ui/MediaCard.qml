// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The featured source as a card. The user's card blocks are measured, then the core's fitCard()
// picks the shape for this size (cover above, cover left, a bar, or a tiny cover with play/pause)
// and which low-priority blocks to leave out (chips, album, source, times, volume, artist).
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid

Item {
    id: card

    property var sources: null
    property var player: null
    property int look: 0
    property color accent: Kirigami.Theme.highlightColor
    property color textColor: Kirigami.Theme.textColor
    property real spacing: Kirigami.Units.smallSpacing
    /// Pointer position in this item's coordinates, for the Liquid cover tilt.
    property point pointer: Qt.point(width / 2, height / 2)
    property bool pointerHovered: false

    /// The card blocks and layout; the settings previews pass the page's values instead.
    property string blocksSpec: Plasmoid.configuration.cardBlocks
    property int layoutMode: Plasmoid.configuration.cardLayout
    /// Rows for the chips block: the sources model, or sample rows in a preview.
    property var chipModel: sources

    readonly property var blocks: Plasmoid.blocks(blocksSpec, 0)
    readonly property bool coverOn: blocks.some(b => b.id === "cover" && b.visible)
    readonly property var textIds: blocks.filter(b => b.visible && b.id !== "cover").map(b => b.id)
    readonly property real typeScale: Math.max(0.8, Math.min(1.45, Math.min(width, height * 1.4) / 280))

    /// Bumped whenever a block's height changes, so the fit is computed again.
    property int measureRevision: 0
    readonly property var fit: {
        measureRevision;
        const measured = [];
        for (let i = 0; i < textIds.length; ++i) {
            const item = measurer.itemAt(i);
            measured.push({ id: textIds[i], height: item ? item.implicitHeight : 0 });
        }
        return Plasmoid.fitCard(width, height, measured, coverOn, layoutMode, 0, spacing);
    }
    readonly property string shape: fit.shape
    readonly property real coverSize: fit.coverSize
    readonly property bool bar: shape === "bar"
    readonly property bool tiny: shape === "tiny"

    function shown(id) {
        if (tiny || fit.dropped.indexOf(id) >= 0) {
            return false;
        }
        if (bar) {
            return id === "title" || id === "artist" || id === "scrubber";
        }
        return true;
    }

    // ---- Cover ----
    CoverArt {
        id: cover
        visible: card.coverOn && card.coverSize > 0
        width: card.coverSize
        height: card.coverSize
        x: card.shape === "column" ? Math.round((card.width - width) / 2) : (card.tiny ? Math.round((card.width - width) / 2) : 0)
        y: card.shape === "column" ? Math.round(column.topOffset) : Math.round((card.height - height) / 2)
        source: card.player ? card.player.artUrl : ""
        fallbackIcon: card.sources && card.player ? card.sources.iconFor(card.player) : "media-album-cover"
        accent: card.accent
        textColor: card.textColor
        look: card.look
        tilt: card.look === 0 && card.pointerHovered && !card.tiny
        pointer: Qt.point(card.pointer.x - x, card.pointer.y - y)

        // Tiny: play/pause sits on the cover.
        TransportControls {
            visible: card.tiny
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: Math.round(parent.width * 0.06)
            player: card.player
            sources: card.sources
            accent: card.accent
            textColor: card.textColor
            look: 0
            showSkip: false
            buttonSize: Math.round(Math.max(Kirigami.Units.iconSizes.small, parent.width * 0.22))
        }
    }

    // ---- Text column ----
    // Every enabled text block lives here once; the fit only hides blocks and moves the column.
    ColumnLayout {
        id: column

        readonly property real coverGap: cover.visible ? card.spacing * (card.shape === "column" ? 1.5 : 2) : 0
        readonly property real topOffset: Math.max(0, (card.height - (cover.visible ? card.coverSize + coverGap : 0) - implicitHeight) / 2)

        visible: !card.tiny
        spacing: card.spacing
        x: card.shape === "column" || !cover.visible ? 0 : card.coverSize + coverGap
        width: card.shape === "column" || !cover.visible
            ? card.width
            : card.width - x - (card.bar ? barControls.width + card.spacing * 2 : 0)
        y: card.shape === "column"
            ? Math.round(topOffset + (cover.visible ? card.coverSize + coverGap : 0))
            : Math.round((card.height - implicitHeight) / 2)

        Repeater {
            id: measurer
            model: card.textIds

            CardBlock {
                required property string modelData
                blockId: modelData
                visible: card.shown(modelData)
                player: card.player
                sources: card.sources
                chipModel: card.chipModel
                accent: card.accent
                textColor: card.textColor
                look: card.look
                typeScale: card.typeScale
                onImplicitHeightChanged: card.measureRevision++
            }
            onItemAdded: card.measureRevision++
            onItemRemoved: card.measureRevision++
        }
    }

    // ---- Bar: controls on the right ----
    TransportControls {
        id: barControls
        visible: card.bar
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        player: card.player
        sources: card.sources
        accent: card.accent
        textColor: card.textColor
        look: card.look
        showSkip: card.width > Kirigami.Units.gridUnit * 22
        buttonSize: Math.round(Math.min(Kirigami.Units.iconSizes.medium * card.typeScale, card.height * 0.42))
    }
}
