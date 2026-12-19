// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/ArchVersion.hpp"
#include "core/UpdaterTypes.hpp"

#include <algorithm>
#include <cctype>

namespace fluctus::updater::core {

namespace {

[[nodiscard]] bool isAsciiDigit(char ch) noexcept {
    return ch >= '0' && ch <= '9';
}

[[nodiscard]] bool isAsciiAlpha(char ch) noexcept {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

[[nodiscard]] bool isAsciiAlnum(char ch) noexcept {
    return isAsciiDigit(ch) || isAsciiAlpha(ch);
}

[[nodiscard]] bool equalsIgnoreCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) {
            return false;
        }
    }
    return true;
}

/// RPM/ALPM `rpmvercmp` segment comparator on version or release strings.
[[nodiscard]] int rpmVerCmp(std::string_view a, std::string_view b) noexcept {
    if (a == b) {
        return 0;
    }

    std::size_t i = 0;
    std::size_t j = 0;

    while (i < a.size() && j < b.size()) {
        const std::size_t sepStartI = i;
        const std::size_t sepStartJ = j;

        while (i < a.size() && !isAsciiAlnum(a[i])) {
            ++i;
        }
        while (j < b.size() && !isAsciiAlnum(b[j])) {
            ++j;
        }

        // Different separator lengths matter in ALPM (`1.0-1` vs `1..0-1`)
        if ((i - sepStartI) != (j - sepStartJ)) {
            return (i - sepStartI) < (j - sepStartJ) ? -1 : 1;
        }

        if (i >= a.size() || j >= b.size()) {
            break;
        }

        const bool digitA = isAsciiDigit(a[i]);
        const bool digitB = isAsciiDigit(b[j]);
        if (digitA != digitB) {
            // Numeric segments are newer than alphabetic segments.
            return digitA ? 1 : -1;
        }

        const std::size_t segStartI = i;
        const std::size_t segStartJ = j;
        if (digitA) {
            while (i < a.size() && isAsciiDigit(a[i])) {
                ++i;
            }
            while (j < b.size() && isAsciiDigit(b[j])) {
                ++j;
            }
            std::string_view segA = a.substr(segStartI, i - segStartI);
            std::string_view segB = b.substr(segStartJ, j - segStartJ);
            while (segA.size() > 1 && segA.front() == '0') {
                segA.remove_prefix(1);
            }
            while (segB.size() > 1 && segB.front() == '0') {
                segB.remove_prefix(1);
            }
            if (segA.size() != segB.size()) {
                return segA.size() < segB.size() ? -1 : 1;
            }
            const int cmp = segA.compare(segB);
            if (cmp != 0) {
                return cmp < 0 ? -1 : 1;
            }
        } else {
            while (i < a.size() && isAsciiAlpha(a[i])) {
                ++i;
            }
            while (j < b.size() && isAsciiAlpha(b[j])) {
                ++j;
            }
            const std::string_view segA = a.substr(segStartI, i - segStartI);
            const std::string_view segB = b.substr(segStartJ, j - segStartJ);
            const int cmp = segA.compare(segB);
            if (cmp != 0) {
                return cmp < 0 ? -1 : 1;
            }
        }
    }

    if (i == a.size() && j == b.size()) {
        return 0;
    }

    // Trailing alpha segment is considered *older* (e.g. `1.0a` < `1.0`),
    // while trailing separator/digit is considered *newer* (`1.0.1` > `1.0`).
    if (i < a.size()) {
        return isAsciiAlpha(a[i]) ? -1 : 1;
    }
    return isAsciiAlpha(b[j]) ? 1 : -1;
}

} // namespace

Severity parseSeverity(std::string_view text) noexcept {
    if (equalsIgnoreCase(text, "critical")) {
        return Severity::Critical;
    }
    if (equalsIgnoreCase(text, "high")) {
        return Severity::High;
    }
    if (equalsIgnoreCase(text, "medium")) {
        return Severity::Medium;
    }
    if (equalsIgnoreCase(text, "low")) {
        return Severity::Low;
    }
    return Severity::None;
}

bool parseMoodKey(std::string_view key, Mood &out) noexcept {
    if (equalsIgnoreCase(key, "updating")) {
        out = Mood::Updating;
        return true;
    }
    if (equalsIgnoreCase(key, "celebrating")) {
        out = Mood::Celebrating;
        return true;
    }
    if (equalsIgnoreCase(key, "happy")) {
        out = Mood::Happy;
        return true;
    }
    if (equalsIgnoreCase(key, "curious")) {
        out = Mood::Curious;
        return true;
    }
    if (equalsIgnoreCase(key, "bored")) {
        out = Mood::Bored;
        return true;
    }
    if (equalsIgnoreCase(key, "sad")) {
        out = Mood::Sad;
        return true;
    }
    if (equalsIgnoreCase(key, "dramatic")) {
        out = Mood::Dramatic;
        return true;
    }
    return false;
}

SplitArchVersion splitArchVersion(std::string_view evr) noexcept {
    SplitArchVersion out{};
    out.epoch = "0";

    const std::size_t colon = evr.find(':');
    if (colon != std::string_view::npos && colon > 0) {
        const std::string_view maybeEpoch = evr.substr(0, colon);
        if (std::ranges::all_of(maybeEpoch, isAsciiDigit)) {
            out.epoch = maybeEpoch;
            evr.remove_prefix(colon + 1);
        }
    }

    const std::size_t dash = evr.rfind('-');
    if (dash != std::string_view::npos) {
        out.version = evr.substr(0, dash);
        out.release = evr.substr(dash + 1);
    } else {
        out.version = evr;
    }
    return out;
}

int compareArchVersions(std::string_view a, std::string_view b) noexcept {
    if (a == b) {
        return 0;
    }
    const SplitArchVersion va = splitArchVersion(a);
    const SplitArchVersion vb = splitArchVersion(b);

    if (const int epochCmp = rpmVerCmp(va.epoch, vb.epoch); epochCmp != 0) {
        return epochCmp;
    }
    if (const int verCmp = rpmVerCmp(va.version, vb.version); verCmp != 0) {
        return verCmp;
    }
    if (!va.release.empty() && !vb.release.empty()) {
        return rpmVerCmp(va.release, vb.release);
    }
    return 0;
}

bool isUpstreamVersionBump(std::string_view oldVer, std::string_view newVer) noexcept {
    if (oldVer.empty() || newVer.empty()) {
        return true;
    }
    const SplitArchVersion a = splitArchVersion(oldVer);
    const SplitArchVersion b = splitArchVersion(newVer);
    return a.epoch != b.epoch || a.version != b.version;
}

} // namespace fluctus::updater::core
