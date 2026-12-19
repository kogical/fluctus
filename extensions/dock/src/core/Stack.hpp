// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fluctus::core {

/// Canonical comparison key for an app storage ID (".desktop" ID, Flatpak or Chromium web app):
/// trimmed, ASCII-lowercased, without a leading "applications:" scheme and a trailing ".desktop".
/// Matches the normalisation DockLayoutItem applies to task identities.
[[nodiscard]] std::string normalizeStorageId(std::string_view id);

/// Per-stack overrides of the dock-wide stack settings; -1 means "use the dock's default".
struct StackOptions {
    int iconSize = -1;       ///< 0 small, 1 medium, 2 large, 3 huge
    int columns = -1;        ///< 0 automatic, 2..6 fixed
    int openAnimation = -1;  ///< 0 grow out of the tooltip, 1 slide in, 2 genie
    int openDurationMs = -1; ///< 0 instant
    int openOnHover = -1;    ///< 0 click only, 1 hover opens it too
    int runningDot = -1;     ///< 0 hidden, 1 shown while one of its apps runs
    int tileAnimationMs = -1; ///< drop feedback length, 0 instant
    int cornerSize = -1;     ///< per mille of the tile side, 0..500
    int cornerCurve = -1;    ///< per mille, 0 = straight cut .. 1000 = squarest
    int digitHints = -1;     ///< 0 hidden, 1 numbers the apps when Meta+N opens the stack

    [[nodiscard]] bool operator==(const StackOptions &) const = default;
};

/// The option names (as stored and as the settings page passes them) and their fields.
inline constexpr std::array kStackOptionFields{
    std::pair{std::string_view("iconSize"), &StackOptions::iconSize},
    std::pair{std::string_view("columns"), &StackOptions::columns},
    std::pair{std::string_view("openAnimation"), &StackOptions::openAnimation},
    std::pair{std::string_view("openDurationMs"), &StackOptions::openDurationMs},
    std::pair{std::string_view("openOnHover"), &StackOptions::openOnHover},
    std::pair{std::string_view("runningDot"), &StackOptions::runningDot},
    std::pair{std::string_view("tileAnimationMs"), &StackOptions::tileAnimationMs},
    std::pair{std::string_view("cornerSize"), &StackOptions::cornerSize},
    std::pair{std::string_view("cornerCurve"), &StackOptions::cornerCurve},
    std::pair{std::string_view("digitHints"), &StackOptions::digitHints},
};

/// A named, ordered group of apps. Apps are kept in the form they were added (trimmed) and
/// compared by `normalizeStorageId`, so "Firefox.desktop" and "firefox" are the same app.
class Stack {
public:
    Stack() = default;
    Stack(std::string id, std::string name, std::string iconName = {});

    [[nodiscard]] const std::string &id() const noexcept { return m_id; }
    [[nodiscard]] const std::string &name() const noexcept { return m_name; }
    [[nodiscard]] const std::string &iconName() const noexcept { return m_iconName; }
    [[nodiscard]] const std::vector<std::string> &apps() const noexcept { return m_apps; }
    [[nodiscard]] std::size_t size() const noexcept { return m_apps.size(); }
    [[nodiscard]] bool empty() const noexcept { return m_apps.empty(); }

    void setName(std::string name) { m_name = std::move(name); }
    void setIconName(std::string iconName) { m_iconName = std::move(iconName); }
    [[nodiscard]] const StackOptions &options() const noexcept { return m_options; }
    void setOptions(const StackOptions &options) { m_options = options; }

    /// Index of the app, or -1 when absent.
    [[nodiscard]] int indexOf(std::string_view storageId) const;
    [[nodiscard]] bool contains(std::string_view storageId) const { return indexOf(storageId) >= 0; }

    /// Appends (or inserts at `position`, clamped to the end). Returns false and changes nothing
    /// for an empty ID or a duplicate.
    bool add(std::string_view storageId, int position = -1);
    /// Removes the app. Returns false when it is not in the stack.
    bool remove(std::string_view storageId);
    /// Moves the app at `from` so that it ends up at index `to` (Qt-style final position).
    /// Returns false for out-of-range indices; `from == to` is a successful no-op.
    bool move(int from, int to);

    [[nodiscard]] bool operator==(const Stack &) const = default;

private:
    std::string m_id;
    std::string m_name;
    std::string m_iconName;
    std::vector<std::string> m_apps;
    StackOptions m_options;
};

} // namespace fluctus::core
