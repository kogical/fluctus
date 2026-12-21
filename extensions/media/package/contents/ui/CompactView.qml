// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The panel strip: the user's strip blocks (cover, title, artist, previous, play/pause, next);
// just the cover on vertical panels. Click unfolds the widget, middle-click plays or
// pauses, the wheel changes volume or seeks. With nothing playing it hides, or shows a
// placeholder; it always shows in Edit Mode so it can still be found.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid

MouseArea {
    id: compact

    required property var sources
    required property var player
    required property bool isVertical

    signal toggleRequested()

    readonly property var cfg: Plasmoid.configuration
    readonly property var blocks: Plasmoid.blocks(cfg.stripBlocks, 2)
    readonly property bool inEditMode: Boolean(
        Plasmoid.containment && Plasmoid.containment.corona && Plasmoid.containment.corona.editMode
    )
    readonly property bool hidden: player === null && cfg.panelEmpty === 0 && !inEditMode
    /// Vertical panels have room for the cover alone; horizontal ones, however thin, get the strip
    /// scaled to their height.
    readonly property bool coverOnly: isVertical
    readonly property real artSize: isVertical
        ? Math.max(Kirigami.Units.iconSizes.small, width - Kirigami.Units.smallSpacing * 2)
        : Math.max(12, Math.min(height - 2, Math.max(Kirigami.Units.iconSizes.small, height - Kirigami.Units.smallSpacing * 2)))
    /// Thin panels get the small font so text keeps a margin.
    readonly property font stripFont: height < Kirigami.Units.gridUnit * 1.6 ? Kirigami.Theme.smallFont : Kirigami.Theme.defaultFont
    readonly property var app: player ? (Plasmoid.audio.revision, Plasmoid.audio.appFor(player)) : null

    function has(id) {
        for (let i = 0; i < blocks.length; ++i) {
            if (blocks[i].id === id) {
                return blocks[i].visible;
            }
        }
        return false;
    }

    hoverEnabled: true
    acceptedButtons: Qt.LeftButton | Qt.MiddleButton

    /// Space on each side in a horizontal panel, so the strip doesn't touch its neighbours.
    readonly property real sideMargin: isVertical ? 0 : Kirigami.Units.smallSpacing
    readonly property real stripWidth: strip.implicitWidth + sideMargin * 2

    Layout.minimumWidth: hidden ? 0 : (isVertical ? artSize : stripWidth)
    Layout.preferredWidth: Layout.minimumWidth
    Layout.maximumWidth: hidden ? 0 : (isVertical ? -1 : stripWidth)
    Layout.minimumHeight: hidden ? 0 : (isVertical ? artSize : Kirigami.Units.iconSizes.small)
    Layout.preferredHeight: Layout.minimumHeight

    onClicked: mouse => {
        if (mouse.button === Qt.MiddleButton) {
            if (player) {
                player.playPause();
            }
        } else {
            compact.toggleRequested();
        }
    }

    onWheel: wheel => {
        if (!player || cfg.panelWheel === 2) {
            return;
        }
        const steps = wheel.angleDelta.y / 120;
        if (cfg.panelWheel === 1) {
            if (player.canSeek) {
                player.seek(Math.round(steps * 5000000));
            }
            return;
        }
        let level = -1;
        if (app) {
            level = Math.max(0, Math.min(1, app.volume + steps * 0.05));
            app.volume = level;
        } else if (player.canControl) {
            level = Math.max(0, Math.min(1, player.volume + steps * 0.05));
            player.setVolume(level);
        }
        // Plasma's own volume popup, named after the player, as its audio applet shows it.
        if (level >= 0) {
            Plasmoid.showVolumeOsd(level, player.identity, sources ? sources.iconFor(player) : "audio-volume-high");
        }
    }

    RowLayout {
        id: strip
        // Plasma's CompactApplet forces `visible` on this representation back to true, so the
        // contents hide themselves. Otherwise they are painted over the neighbouring widget.
        opacity: compact.hidden ? 0 : 1
        enabled: !compact.hidden
        anchors.fill: parent
        anchors.leftMargin: compact.sideMargin
        anchors.rightMargin: compact.sideMargin
        spacing: Kirigami.Units.smallSpacing

        Repeater {
            model: compact.blocks.filter(b => b.visible && (!compact.coverOnly || b.id === "cover"))
            delegate: Loader {
                required property var modelData
                Layout.alignment: Qt.AlignVCenter
                sourceComponent: {
                    switch (modelData.id) {
                    case "cover": return coverComponent;
                    case "title": return titleComponent;
                    case "artist": return artistComponent;
                    case "prev": return prevComponent;
                    case "playpause": return playComponent;
                    case "next": return nextComponent;
                    default: return null;
                    }
                }
            }
        }

        // A strip with no visible block still needs something to click.
        Kirigami.Icon {
            visible: compact.blocks.filter(b => b.visible && (!compact.coverOnly || b.id === "cover")).length === 0
            Layout.preferredWidth: compact.artSize
            Layout.preferredHeight: compact.artSize
            source: "applications-multimedia"
        }
    }

    Component {
        id: coverComponent
        CoverArt {
            implicitWidth: compact.artSize
            implicitHeight: compact.artSize
            width: compact.artSize
            height: compact.artSize
            source: compact.player ? compact.player.artUrl : ""
            fallbackIcon: compact.sources && compact.player ? compact.sources.iconFor(compact.player) : "media-album-cover"
            look: 2
            radius: Math.max(3, width * 0.15)
        }
    }

    Component {
        id: titleComponent
        QQC2.Label {
            width: Math.min(implicitWidth, Kirigami.Units.gridUnit * 10)
            text: compact.player
                ? (compact.player.track.length > 0 ? compact.player.track : compact.player.identity)
                : i18n("Nothing playing")
            font: compact.stripFont
            elide: Text.ElideRight
            textFormat: Text.PlainText
            opacity: compact.player ? 1 : 0.6
        }
    }

    Component {
        id: artistComponent
        QQC2.Label {
            width: Math.min(implicitWidth, Kirigami.Units.gridUnit * 8)
            visible: compact.player !== null && compact.player.artist.length > 0
            text: compact.player ? compact.player.artist : ""
            font: compact.stripFont
            opacity: 0.65
            elide: Text.ElideRight
            textFormat: Text.PlainText
        }
    }

    component StripButton: QQC2.ToolButton {
        implicitWidth: compact.artSize
        implicitHeight: compact.artSize
        display: QQC2.AbstractButton.IconOnly
        enabled: compact.player !== null
        padding: 0
        icon.width: Math.round(compact.artSize * 0.8)
        icon.height: icon.width
    }

    Component {
        id: prevComponent
        StripButton {
            icon.name: "media-skip-backward"
            text: i18n("Previous")
            enabled: compact.player !== null && compact.player.canGoPrevious
            onClicked: compact.player.previous()
        }
    }

    Component {
        id: playComponent
        StripButton {
            icon.name: compact.player && compact.player.playing ? "media-playback-pause" : "media-playback-start"
            text: compact.player && compact.player.playing ? i18n("Pause") : i18n("Play")
            onClicked: compact.player.playPause()
        }
    }

    Component {
        id: nextComponent
        StripButton {
            icon.name: "media-skip-forward"
            text: i18n("Next")
            enabled: compact.player !== null && compact.player.canGoNext
            onClicked: compact.player.next()
        }
    }
}
