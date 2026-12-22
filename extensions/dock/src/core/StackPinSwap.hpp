// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fluctus::core {

/// Drag-to-create: the pinned launcher list after the app pinned as `draggedUrl` was dropped on
/// the app pinned as `targetUrl` and the two became the stack whose anchor is `anchorUrl`.
///
/// `launchers` is the stored launcher list (TasksModel.launcherList). An entry may start with an
/// activity prefix "[activity,...]\n": it starts with '[' and its first '\n' is at an index > 0
/// (same rule as StackAnchors::activityPrefixLength). URLs are compared exactly, after the prefix.
///
/// The target's entry becomes `anchorUrl` behind the target's own prefix, in the target's place;
/// the dragged entry is removed; every other entry keeps its exact text and order.
/// Returns std::nullopt (the caller changes nothing) when any URL is empty, the two URLs are the
/// same, either one is not pinned or pinned more than once, or `anchorUrl` is already pinned.
[[nodiscard]] std::optional<std::vector<std::string>>
swapPinsForStack(const std::vector<std::string> &launchers, std::string_view targetUrl,
                 std::string_view draggedUrl, std::string_view anchorUrl);

} // namespace fluctus::core
