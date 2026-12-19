// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Shared colour and text helpers for every Fluctus Media view.
.pragma library

function luminance(c) {
    return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b;
}

/// True when content is drawn as light text on a dark surface.
function isDark(textColor) {
    return luminance(textColor) > 0.5;
}

/// `color` at `alpha`, for tracks, hairlines and washes derived from another colour.
function alpha(color, a) {
    return Qt.rgba(color.r, color.g, color.b, a);
}

/// `a` blended towards `b` by `t` (0..1).
function mix(a, b, t) {
    return Qt.rgba(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

/// A cover colour made usable as an accent on this surface: lifted on dark surfaces, deepened
/// on light ones, so a near-black cover still gives a visible scrubber.
function accentFor(cover, dark) {
    const l = luminance(cover);
    if (dark && l < 0.45) {
        return mix(cover, Qt.rgba(1, 1, 1, 1), Math.min(0.6, 0.45 - l + 0.15));
    }
    if (!dark && l > 0.55) {
        return mix(cover, Qt.rgba(0, 0, 0, 1), Math.min(0.6, l - 0.55 + 0.15));
    }
    return cover;
}

/// 83:07 or 1:02:03 from microseconds.
function formatTime(us) {
    if (!(us > 0)) {
        return "0:00";
    }
    const total = Math.floor(us / 1000000);
    const h = Math.floor(total / 3600);
    const m = Math.floor((total % 3600) / 60);
    const s = total % 60;
    const ss = s < 10 ? "0" + s : "" + s;
    if (h > 0) {
        return h + ":" + (m < 10 ? "0" + m : m) + ":" + ss;
    }
    return m + ":" + ss;
}
