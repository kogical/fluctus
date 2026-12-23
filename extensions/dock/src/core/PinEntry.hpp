// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fluctus::core {

/// Turns a pin's stored URL into the URL its dock tile reports (TasksModel's launcher URL
/// without icon data): a pin stored as `preferred://browser` reports the browser's own
/// `applications:` URL; most pins report their stored URL unchanged.
using LauncherResolver = std::function<std::string(std::string_view storedUrl)>;

/// The stored URL inside one entry of TasksModel's launcher list. An entry that starts with
/// '[' and has its first '\n' after index 0 carries an activity prefix up to and including
/// that '\n', which is not part of the URL; any other entry is all URL.
[[nodiscard]] std::string_view storedLauncherUrl(std::string_view entry);

/// Drag-to-create: the stored URL of the one pin that resolves to exactly `tileUrl`, or
/// std::nullopt when `tileUrl` is empty, when no pin resolves to it, or when more than one does.
/// Exact comparison: no case folding, trimming or prefix matching.
[[nodiscard]] std::optional<std::string> findPinEntry(const std::vector<std::string> &launchers,
                                                      std::string_view tileUrl,
                                                      const LauncherResolver &resolve);

/// Drag-to-create: every resolved URL that exactly one pin resolves to, each once, in the order
/// of the launcher list. Pins that resolve to an empty URL are left out.
[[nodiscard]] std::vector<std::string> uniquePinUrls(const std::vector<std::string> &launchers,
                                                     const LauncherResolver &resolve);

} // namespace fluctus::core
