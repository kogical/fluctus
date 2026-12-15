// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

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

    /// Flat record for persistence: `[id, name, iconName, app...]`. KConfig stores it as one
    /// string list, so no escaping scheme of our own is needed.
    [[nodiscard]] std::vector<std::string> serialize() const;
    /// Inverse of `serialize`. Returns false (and leaves `out` untouched) when the record has no
    /// ID. Empty and duplicate app entries are dropped.
    [[nodiscard]] static bool deserialize(const std::vector<std::string> &record, Stack &out);

    [[nodiscard]] bool operator==(const Stack &) const = default;

private:
    std::string m_id;
    std::string m_name;
    std::string m_iconName;
    std::vector<std::string> m_apps;
};

} // namespace fluctus::core
