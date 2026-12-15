// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "core/Stack.hpp"

#include <vector>

namespace fluctus::core {

/// Where the user's stacks live. Deliberately minimal (whole-list load and save) so another
/// backend can replace the KConfig one without touching callers.
///
/// Contract:
///  - `load()` returns stacks in the backend's stack order; an absent store is an empty list.
///  - `save()` upserts the given stacks. It never deletes a stack the list no longer contains:
///    a stack that was unpinned from the dock keeps its entry (orphans), because no action in
///    the dock may delete user data.
///  - That order is the settings-page order only. The order of stack tiles in the dock is the
///    order of their anchors in the dock's launcher list and is not stored here.
class StackStore {
public:
    virtual ~StackStore() = default;

    [[nodiscard]] virtual std::vector<Stack> load() = 0;
    /// Returns false when the data could not be written.
    [[nodiscard]] virtual bool save(const std::vector<Stack> &stacks) = 0;
};

} // namespace fluctus::core
