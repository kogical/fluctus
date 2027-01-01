// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later

#include "binding.hpp"

#include <algorithm>

namespace fluctus::glass {

namespace {

constexpr int kMinimumScore = 4;
// Enough to prefer an equal window without a blur region yet, too little to prefer one of the
// wrong size.
constexpr int kContestedPenalty = 6;
// Halves of one merged blur island overlap it by 0.5: those are separate pieces.
constexpr qreal kSameGlassIoU = 0.6;

[[nodiscard]] int effectiveScore(const WindowCandidate &candidate) {
    return candidate.score - (candidate.contested ? kContestedPenalty : 0);
}

} // namespace

QUuid pickWindow(std::span<const WindowCandidate> candidates, const QUuid &current) {
    const WindowCandidate *best = nullptr;
    const WindowCandidate *bound = nullptr;
    bool positionFound = false;
    for (const WindowCandidate &candidate : candidates) {
        if (!current.isNull() && candidate.window == current) {
            bound = &candidate;
        }
        if (candidate.score < kMinimumScore) {
            continue;
        }
        positionFound = positionFound || candidate.atPosition;
        if (!best || effectiveScore(candidate) > effectiveScore(*best)) {
            best = &candidate;
        }
    }
    if (bound) {
        // Sizes disagree for a moment during every resize, so a lower score alone is no reason to move.
        const bool misplaced = positionFound && !bound->atPosition;
        if ((!bound->contested && !misplaced) || !best || effectiveScore(*best) <= effectiveScore(*bound)) {
            return current;
        }
    }
    return best ? best->window : QUuid();
}

bool sameGlass(const GlassShape &a, const GlassShape &b) {
    return intersectionOverUnion(a.rect, b.rect) >= kSameGlassIoU;
}

bool sameGlass(const Material &a, const Material &b) {
    if (a.shapes.empty() || b.shapes.empty()) {
        return a.shapes.empty() && b.shapes.empty(); // both take the whole blur region
    }
    return std::ranges::any_of(a.shapes, [&b](const GlassShape &shape) {
        return std::ranges::any_of(b.shapes, [&shape](const GlassShape &other) {
            return sameGlass(shape, other);
        });
    });
}

} // namespace fluctus::glass
