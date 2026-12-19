// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Fluctus Media: on the desktop the whole widget (a card, a list or "Nothing playing"); in a
// panel a strip of the playing track that unfolds the same widget.
import QtQuick
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasmoid

PlasmoidItem {
    id: root

    readonly property bool isVerticalPanel: Plasmoid.formFactor === PlasmaCore.Types.Vertical
    readonly property bool inPanel: Plasmoid.formFactor === PlasmaCore.Types.Horizontal || isVerticalPanel
    readonly property var sources: Plasmoid.sources
    readonly property var best: sources ? sources.best : null
    readonly property var cfg: Plasmoid.configuration

    preferredRepresentation: inPanel ? compactRepresentation : fullRepresentation

    // On the desktop the widget draws its own glass (Liquid or Frosted); with "Plasma theme"
    // Plasma's own card is used instead.
    Plasmoid.backgroundHints: (!inPanel && cfg.surfaceMaterial !== 2)
        ? PlasmaCore.Types.NoBackground
        : PlasmaCore.Types.DefaultBackground

    Plasmoid.icon: best && best.playing ? "media-playback-playing" : "applications-multimedia"
    // In the system tray a passive widget folds away while nothing plays.
    Plasmoid.status: best && best.playing ? PlasmaCore.Types.ActiveStatus : PlasmaCore.Types.PassiveStatus

    toolTipMainText: best ? (best.track.length > 0 ? best.track : best.identity) : i18n("Nothing playing")
    toolTipSubText: {
        if (!best) {
            return "";
        }
        const parts = [];
        if (best.artist.length > 0) {
            parts.push(best.artist);
        }
        if (best.identity.length > 0 && best.identity !== best.track) {
            parts.push(best.identity);
        }
        return parts.join(" · ");
    }

    function blocksShow(spec, id) {
        return String(spec).split(",").indexOf(id) >= 0;
    }

    // Per-app volume connects to PulseAudio only while something shows it.
    Binding {
        target: Plasmoid.audio
        property: "enabled"
        value: root.blocksShow(root.cfg.cardBlocks, "volume")
            || root.blocksShow(root.cfg.rowBlocks, "volume")
            || root.cfg.showOtherApps
            || (root.inPanel && root.cfg.panelWheel === 0)
    }
    Binding {
        target: root.sources
        property: "excludedKeys"
        value: root.cfg.excludedSources
    }
    Binding {
        target: root.sources
        property: "hideKdeConnect"
        value: root.cfg.hideKdeConnect
    }
    Binding {
        target: root.sources
        property: "hideBrowsers"
        value: root.cfg.hideBrowsers
    }
    Binding {
        target: root.sources
        property: "pausedTimeout"
        value: root.cfg.pausedTimeout * 1000
    }

    // Remembers every source seen, so the Sources page can list apps that are not open now.
    Connections {
        target: root.sources
        function onSourceSeen(key, name, iconName) {
            if (!key || key.length === 0) {
                return;
            }
            const entry = key + "|" + (name || key) + "|" + (iconName || "");
            const known = (root.cfg.knownSources || []).slice();
            for (let i = 0; i < known.length; ++i) {
                if (String(known[i]).split("|")[0] === key) {
                    if (known[i] === entry) {
                        return;
                    }
                    known[i] = entry;
                    root.cfg.knownSources = known;
                    return;
                }
            }
            known.push(entry);
            root.cfg.knownSources = known;
        }
    }

    compactRepresentation: CompactView {
        sources: root.sources
        player: root.best
        isVertical: root.isVerticalPanel
        onToggleRequested: root.expanded = !root.expanded
    }

    fullRepresentation: FullView {
        sources: root.sources
        inPanel: root.inPanel
    }
}
