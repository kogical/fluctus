// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Whole-widget presets for the Presets settings page. Keys in `values` are Plasmoid.configuration
// entry names (see config/main.xml). `cardBlocks` and `rowBlocks` are block specs; the page
// normalises them through Plasmoid before comparing or writing. Presets on Liquid Glass fall back
// to Frosted by themselves when Fluctus Glass is not running, so none is ever locked.
.pragma library

var presets = [
    {
        id: "fluctus",
        name: "Fluctus",
        description: "A card for what's playing, a list once more is. Liquid Glass tinted by the cover.",
        preview: "card",
        values: {
            mode: 0, cardLayout: 0, look: 0, coverTint: true, surfaceMaterial: 0, cornerRadius: 22,
            cardBlocks: "cover,title,artist,album,scrubber,times,controls,-volume,source,chips",
            rowBlocks: "cover,badge,title,subtitle,-volume,prev,playpause,next"
        }
    },
    {
        id: "nowPlaying",
        name: "Now Playing",
        description: "Always one card for what you're listening to, its cover blurred behind it.",
        preview: "card",
        values: {
            mode: 1, cardLayout: 0, look: 1, coverTint: true, surfaceMaterial: 0, cornerRadius: 26,
            cardBlocks: "cover,title,artist,album,scrubber,times,controls,-volume,-source,chips",
            rowBlocks: "cover,badge,title,subtitle,-volume,prev,playpause,next"
        }
    },
    {
        id: "mixer",
        name: "Mixer",
        description: "Always a list of every app, each with its own volume slider.",
        preview: "list",
        values: {
            mode: 2, cardLayout: 0, look: 0, coverTint: true, surfaceMaterial: 0, cornerRadius: 22,
            cardBlocks: "cover,title,artist,album,scrubber,times,controls,volume,source,chips",
            rowBlocks: "cover,badge,title,subtitle,volume,playpause,next"
        }
    },
    {
        id: "pocket",
        name: "Pocket",
        description: "Small and quiet: the cover, the title and the buttons on frosted glass.",
        preview: "card",
        values: {
            mode: 1, cardLayout: 2, look: 2, coverTint: false, surfaceMaterial: 1, cornerRadius: 18,
            cardBlocks: "cover,title,artist,scrubber,controls,-volume",
            rowBlocks: "cover,title,playpause"
        }
    },
    {
        id: "plasma",
        name: "Plasma",
        description: "Blends in with your Plasma theme: no glass, no tint, the same card and list.",
        preview: "card",
        values: {
            mode: 0, cardLayout: 0, look: 2, coverTint: false, surfaceMaterial: 2, cornerRadius: 22,
            cardBlocks: "cover,title,artist,album,scrubber,times,controls,-volume,source,chips",
            rowBlocks: "cover,badge,title,subtitle,-volume,prev,playpause,next"
        }
    }
];

function find(id) {
    for (var i = 0; i < presets.length; ++i) {
        if (presets[i].id === id) {
            return presets[i];
        }
    }
    return null;
}

/// Whether a preset's look depends on Fluctus Glass (it shows as Frosted without it).
function usesLiquidGlass(preset) {
    return preset.values.surfaceMaterial === 0;
}
