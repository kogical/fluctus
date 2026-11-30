// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later

#include "shapes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>

namespace fluctus::glass {

namespace {

// Pieces closer than this are one island: scaling a region to logical pixels can leave seams
// under a pixel wide inside one surface, and those must not split its glass in two.
constexpr qreal kTouchTolerance = 1.0;

class DisjointSet {
public:
    explicit DisjointSet(std::size_t n)
        : m_parent(n) {
        std::iota(m_parent.begin(), m_parent.end(), std::size_t{0});
    }

    [[nodiscard]] std::size_t find(std::size_t i) {
        while (m_parent[i] != i) {
            m_parent[i] = m_parent[m_parent[i]];
            i = m_parent[i];
        }
        return i;
    }

    void unite(std::size_t a, std::size_t b) {
        a = find(a);
        b = find(b);
        if (a != b) {
            m_parent[std::max(a, b)] = std::min(a, b);
        }
    }

private:
    std::vector<std::size_t> m_parent;
};

[[nodiscard]] bool touches(const QRectF &a, const QRectF &b) {
    const QRectF grown = a.adjusted(-kTouchTolerance, -kTouchTolerance, kTouchTolerance, kTouchTolerance);
    return grown.intersects(b);
}

} // namespace

qreal intersectionOverUnion(const QRectF &a, const QRectF &b) {
    if (a.isEmpty() || b.isEmpty()) {
        return 0.0;
    }
    const QRectF inter = a.intersected(b);
    if (inter.isEmpty()) {
        return 0.0;
    }
    const qreal i = inter.width() * inter.height();
    const qreal u = a.width() * a.height() + b.width() * b.height() - i;
    return u > 0.0 ? i / u : 0.0;
}

namespace {

/// Inset of the region from one edge, sampled at pixel centres along that edge, in the local
/// frame of one corner (the corner at the origin, the region extending to +x and +y).
struct Profile {
    std::vector<qreal> at;    ///< sample position along the edge
    std::vector<qreal> inset; ///< distance from the edge to the first covered point there
};

/// Least-squares fit of a circular corner, inset(t) = r - sqrt(r^2 - (r - t)^2) for t < r,
/// to the edge profiles. Gaps (seams, holes) never shorten the outermost rect of a row, so unlike
/// an area count they cannot inflate the result; a square corner fits r = 0 exactly.
[[nodiscard]] qreal fitCorner(const Profile &rows, const Profile &cols, qreal maxRadius) {
    auto error = [&](qreal r) {
        qreal sum = 0.0;
        for (const Profile *profile : {&rows, &cols}) {
            for (std::size_t i = 0; i < profile->at.size(); ++i) {
                const qreal t = profile->at[i];
                const qreal model = t < r ? r - std::sqrt(r * r - (r - t) * (r - t)) : 0.0;
                const qreal d = profile->inset[i] - model;
                sum += d * d;
            }
        }
        return sum;
    };
    // Coarse scan (the error is not unimodal on rasterised arcs), then refine around the best.
    qreal best = 0.0;
    qreal bestError = error(0.0);
    const int coarseSteps = static_cast<int>(maxRadius / 0.25);
    for (int i = 1; i <= coarseSteps; ++i) {
        const qreal r = i * 0.25;
        if (const qreal e = error(r); e < bestError) {
            bestError = e;
            best = r;
        }
    }
    const qreal lo = std::max(0.0, best - 0.25);
    const qreal hi = std::min(maxRadius, best + 0.25);
    const int fineSteps = static_cast<int>((hi - lo) / 0.01);
    for (int i = 0; i <= fineSteps; ++i) {
        const qreal r = lo + i * 0.01;
        if (const qreal e = error(r); e < bestError) {
            bestError = e;
            best = r;
        }
    }
    return best;
}

[[nodiscard]] qreal cornerRadius(std::span<const QRectF> rects, const QRectF &bounds, bool right, bool bottom, qreal maxRadius) {
    // Rects in the corner's local frame.
    std::vector<QRectF> local;
    local.reserve(rects.size());
    for (const QRectF &r : rects) {
        const qreal x = right ? bounds.right() - r.right() : r.left() - bounds.left();
        const qreal y = bottom ? bounds.bottom() - r.bottom() : r.top() - bounds.top();
        local.emplace_back(x, y, r.width(), r.height());
    }
    // Sample both edges out to where the corner has clearly ended (twice the depth at which the
    // edge first reaches the bounds, a few px of margin), capped by the largest possible radius.
    auto profile = [&](bool alongY) {
        Profile out;
        qreal reached = -1.0;
        const auto samples = static_cast<int>(std::lround(maxRadius));
        for (int i = 0; i < samples; ++i) {
            const qreal t = i + 0.5;
            if (reached >= 0.0 && t > 2.0 * reached + 3.0) {
                break;
            }
            qreal inset = std::numeric_limits<qreal>::max();
            for (const QRectF &r : local) {
                const qreal lo = alongY ? r.top() : r.left();
                const qreal hi = alongY ? r.bottom() : r.right();
                if (lo <= t && t < hi) {
                    inset = std::min(inset, alongY ? r.left() : r.top());
                }
            }
            if (inset == std::numeric_limits<qreal>::max()) {
                continue; // a gap at this position: no information
            }
            inset = std::max(0.0, inset);
            if (reached < 0.0 && inset < 0.5) {
                reached = t;
            }
            out.at.push_back(t);
            out.inset.push_back(inset);
        }
        return out;
    };
    return fitCorner(profile(true), profile(false), maxRadius);
}

} // namespace

std::array<qreal, 4> estimateCorners(std::span<const QRectF> rects, const QRectF &bounds) {
    std::array<qreal, 4> corners{};
    if (rects.size() <= 1 || bounds.isEmpty()) {
        return corners;
    }
    const qreal maxRadius = std::min(bounds.width(), bounds.height()) * 0.5;
    corners[0] = cornerRadius(rects, bounds, false, false, maxRadius);
    corners[1] = cornerRadius(rects, bounds, true, false, maxRadius);
    corners[2] = cornerRadius(rects, bounds, false, true, maxRadius);
    corners[3] = cornerRadius(rects, bounds, true, true, maxRadius);
    return corners;
}

qreal combineCorners(const std::array<qreal, 4> &corners) {
    // Square corners are left out: a popup docked to a panel has two of them, and averaging them
    // in would halve the radius of its rounded side. One rounded corner alone (a notch in a square
    // window) is not enough to round the shape; among several, the middle values win so a single
    // odd corner cannot skew the result.
    constexpr qreal kSquare = 1.0;
    std::vector<qreal> rounded;
    for (const qreal c : corners) {
        if (c >= kSquare) {
            rounded.push_back(c);
        }
    }
    if (rounded.size() < 2) {
        return 0.0;
    }
    std::ranges::sort(rounded);
    const std::size_t n = rounded.size();
    return n % 2 == 1 ? rounded[n / 2] : (rounded[n / 2 - 1] + rounded[n / 2]) * 0.5;
}

qreal estimateCornerRadius(std::span<const QRectF> rects, const QRectF &bounds) {
    return combineCorners(estimateCorners(rects, bounds));
}

std::vector<Island> findIslands(std::span<const QRectF> rects) {
    std::vector<Island> islands;
    if (rects.empty()) {
        return islands;
    }
    DisjointSet sets(rects.size());
    for (std::size_t i = 0; i < rects.size(); ++i) {
        for (std::size_t j = i + 1; j < rects.size(); ++j) {
            if (touches(rects[i], rects[j])) {
                sets.unite(i, j);
            }
        }
    }

    std::vector<std::size_t> rootToIsland(rects.size(), rects.size());
    std::vector<std::vector<QRectF>> members;
    for (std::size_t i = 0; i < rects.size(); ++i) {
        if (rects[i].isEmpty()) {
            continue;
        }
        const std::size_t root = sets.find(i);
        if (rootToIsland[root] == rects.size()) {
            rootToIsland[root] = members.size();
            members.emplace_back();
        }
        members[rootToIsland[root]].push_back(rects[i]);
    }

    islands.reserve(members.size());
    for (const auto &group : members) {
        QRectF bounds;
        for (const QRectF &r : group) {
            bounds = bounds.isNull() ? r : bounds.united(r);
        }
        const std::array<qreal, 4> corners = estimateCorners(group, bounds);
        islands.push_back(Island{.rect = bounds, .radius = combineCorners(corners), .corners = corners});
    }
    return islands;
}

int matchIsland(const std::vector<Island> &islands, const QRectF &shape, qreal minIoU) {
    int best = -1;
    qreal bestScore = minIoU;
    for (std::size_t i = 0; i < islands.size(); ++i) {
        const qreal score = intersectionOverUnion(islands[i].rect, shape);
        if (score >= bestScore) {
            bestScore = score;
            best = static_cast<int>(i);
        }
    }
    return best;
}

} // namespace fluctus::glass
