// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which window a glass request belongs to. A client can't name its window to KWin, so the effect
// scores the candidates, and two windows of one process can look the same (a dock on each
// monitor). QtCore only.
#pragma once

#include "material.hpp"

#include <QUuid>

#include <span>

namespace fluctus::glass {

struct WindowCandidate {
    QUuid window;
    int score{0};
    bool contested{false};  ///< another request already draws this request's glass there
    bool atPosition{false}; ///< the window is exactly where the client says its own one is
};

/// The window to bind a request to, or null when none fits. A request stays with `current` unless
/// that window is contested or in the wrong place, and another one fits better.
[[nodiscard]] QUuid pickWindow(std::span<const WindowCandidate> candidates, const QUuid &current);

/// Whether two requests on one window ask for the same piece of glass, not for separate pieces.
[[nodiscard]] bool sameGlass(const GlassShape &a, const GlassShape &b);
[[nodiscard]] bool sameGlass(const Material &a, const Material &b);

} // namespace fluctus::glass
