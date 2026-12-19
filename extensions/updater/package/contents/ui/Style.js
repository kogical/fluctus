// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
.pragma library

function luminance(c) {
    return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b;
}

/// True when content is drawn as light text on a dark surface.
function isDark(textColor) {
    return luminance(textColor) > 0.5;
}

function alpha(color, a) {
    return Qt.rgba(color.r, color.g, color.b, a);
}

function packColor(packColors, key, fallback) {
    if (packColors && packColors[key] && String(packColors[key]).length > 0) {
        return packColors[key];
    }
    return fallback;
}

function rebootColor(dark, packColors) {
    return packColor(packColors, "reboot", dark ? "#ffd60a" : "#e59400");
}

function statusColor(mood, criticalCves, highCves, circuitBreaker, dark, rebootRequired, packColors) {
    if (mood === 0) {
        return packColor(packColors, "updating", dark ? "#40c4ff" : "#007aff");
    }
    if (criticalCves > 0 || circuitBreaker || mood === 6) {
        return packColor(packColors, "dramatic", dark ? "#ff453a" : "#ff3b30");
    }
    if (rebootRequired) {
        return rebootColor(dark, packColors);
    }
    if (mood === 1) {
        return packColor(packColors, "celebrating", dark ? "#30d158" : "#28b14c");
    }
    if (mood === 2) {
        return packColor(packColors, "happy", dark ? "#30d158" : "#28b14c");
    }
    if (mood === 5) {
        return packColor(packColors, "sad", dark ? "#ffd60a" : "#e59400");
    }
    if (highCves > 0 || mood === 4) {
        return packColor(packColors, "bored", dark ? "#ffd60a" : "#e59400");
    }
    return packColor(packColors, "curious", dark ? "#64d2ff" : "#0a84ff");
}

function severityColor(sev, dark) {
    if (sev >= 4) {
        return dark ? "#ff453a" : "#ff3b30";
    }
    if (sev === 3) {
        return dark ? "#ff9f0a" : "#e57c00";
    }
    return dark ? "#64d2ff" : "#0a84ff";
}
