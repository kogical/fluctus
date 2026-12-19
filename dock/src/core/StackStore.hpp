// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "core/Stack.hpp"

#include <string>
#include <vector>

namespace fluctus::core {

/// Where a dock's stacks live. Deliberately minimal (whole-list load and save, plus one explicit
/// delete) so a backend can be replaced without touching callers.
///
/// Contract:
///  - `load()` returns stacks in the backend's stack order; an absent store is an empty list.
///  - `save()` upserts the given stacks. It never deletes a stack the list no longer contains:
///    a stack that was unpinned from the dock keeps its entry (orphans), because no action in
///    the dock may delete user data. It returns false, and writes nothing, when the stored data
///    is unreadable (so it can never overwrite what the user may still repair by hand).
///  - `remove()` is the only way to delete a stack. Call it only from an explicit user action
///    (the settings page's "Delete stack"), never as a side effect of unpinning.
///  - That order is the settings-page order only. The order of stack tiles in the dock is the
///    order of their anchors in the dock's launcher list and is not stored here.
class StackStore {
public:
    virtual ~StackStore() = default;

    [[nodiscard]] virtual std::vector<Stack> load() = 0;
    /// Returns false when the data could not be written.
    [[nodiscard]] virtual bool save(const std::vector<Stack> &stacks) = 0;
    /// Deletes the stack with this id. True when it is gone afterwards (an unknown id counts);
    /// false when the stored data is unreadable or could not be written.
    [[nodiscard]] virtual bool remove(const std::string &id) = 0;

protected:
    // An interface: only implementations may be copied or moved (the test fakes are values).
    StackStore() = default;
    StackStore(const StackStore &) = default;
    StackStore &operator=(const StackStore &) = default;
    StackStore(StackStore &&) = default;
    StackStore &operator=(StackStore &&) = default;
};

} // namespace fluctus::core
