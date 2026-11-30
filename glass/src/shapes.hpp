// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pure geometry helpers (QtCore/QtGui only, no KWin) that turn a window's blur region into
// rounded glass shapes. Unit-tested by tests/test_shapes.cpp.
#pragma once

#include <QRectF>

#include <array>
#include <span>
#include <vector>

namespace fluctus::glass {

/// A connected piece of a blur region.
struct Island {
    QRectF rect;      ///< bounding rect of the piece
    qreal radius{0};  ///< single corner radius for the glass shape (see combineCorners)
    std::array<qreal, 4> corners{}; ///< per-corner estimates: top-left, top-right, bottom-left, bottom-right
};

/// A rounded rect that receives glass.
struct GlassShape {
    QRectF rect;
    qreal radius{0};

    [[nodiscard]] bool operator==(const GlassShape &) const = default;
};

/// Groups touching/overlapping rects (as QRegion / KWin RegionF produce for a rounded polygon)
/// into islands and estimates each island's corner radius.
[[nodiscard]] std::vector<Island> findIslands(std::span<const QRectF> rects);

/// Radius of each corner (top-left, top-right, bottom-left, bottom-right) of a rounded rect
/// approximated by disjoint bands, fitted to the region's edge profile near that corner.
[[nodiscard]] std::array<qreal, 4> estimateCorners(std::span<const QRectF> rects, const QRectF &bounds);

/// One radius for a shape from its per-corner estimates, ignoring square and outlying corners.
[[nodiscard]] qreal combineCorners(const std::array<qreal, 4> &corners);

/// combineCorners(estimateCorners(rects, bounds)).
[[nodiscard]] qreal estimateCornerRadius(std::span<const QRectF> rects, const QRectF &bounds);

/// Index of the island that best overlaps `shape` (intersection over union >= minIoU), or -1.
[[nodiscard]] int matchIsland(const std::vector<Island> &islands, const QRectF &shape, qreal minIoU = 0.3);

/// Intersection over union of two rects (0 when either is empty).
[[nodiscard]] qreal intersectionOverUnion(const QRectF &a, const QRectF &b);

} // namespace fluctus::glass
