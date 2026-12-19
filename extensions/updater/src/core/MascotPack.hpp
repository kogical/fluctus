// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/UpdaterTypes.hpp"

#include <string>
#include <string_view>

namespace fluctus::updater::core {

/// Resolves the relative sprite path for `mood`, gracefully falling back to the nearest available
/// mood sprite when a custom pack only defines a subset (e.g. only `happy` and `sad`).
[[nodiscard]] std::string resolveSpritePath(const MascotPack &pack, Mood mood);

/// Resolves a flavor quip for `mood` using deterministic rotation `seed`, falling back to built-in
/// defaults if the pack omits quips for that mood.
[[nodiscard]] std::string resolveQuip(const MascotPack &pack, Mood mood, std::size_t seed = 0);

/// Resolves an optional custom headline for `mood` from the pack (empty when the pack lets the
/// widget show its dynamic update-count headline).
[[nodiscard]] std::string resolveHeadline(const MascotPack &pack, Mood mood, std::size_t seed = 0);

/// Resolves the relative sprite path for the reboot-waiting state, falling back to `fallbackMood`.
[[nodiscard]] std::string resolveRebootSpritePath(const MascotPack &pack, Mood fallbackMood = Mood::Celebrating);

/// Resolves a reboot-waiting quip from the pack, falling back to a friendly default.
[[nodiscard]] std::string resolveRebootQuip(const MascotPack &pack, std::size_t seed = 0);

/// Resolves an optional custom reboot headline from the pack (empty -> widget uses `"Reboot waiting"`).
[[nodiscard]] std::string resolveRebootHeadline(const MascotPack &pack, std::size_t seed = 0);

/// Resolves an optional color override from `pack.colors` (empty when unset).
[[nodiscard]] std::string resolvePackColor(const MascotPack &pack, std::string_view key);

/// Resolves an optional UI label override from `pack.labels` (empty when unset).
[[nodiscard]] std::string resolvePackLabel(const MascotPack &pack, std::string_view key);

/// Extracts a concise human-readable runner label from a shell update command
/// (e.g. `"paru && flatpak update"` -> `"paru & flatpak"`).
[[nodiscard]] std::string extractUpdateRunnerLabel(std::string_view command);

/// True when the file path points to an animated Qt Quick image format (`.gif` or `.webp`).
[[nodiscard]] bool isAnimatedSpritePath(std::string_view path) noexcept;

/// Validates that a relative path inside a pack does not escape the pack root (no `..` or leading `/`).
[[nodiscard]] bool isSafeRelativePackPath(std::string_view relPath) noexcept;

} // namespace fluctus::updater::core
