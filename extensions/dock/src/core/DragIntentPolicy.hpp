// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <string>

/// Pure C++ drag-intent policy for the Fluctus Dock.
///
/// Decides, from pointer position alone, whether a drag over another app's
/// slot should reorder (the dock's default behaviour) or arm a new stack.
/// No Qt, no QML: the QML layer feeds it numbers and acts on the intent.

namespace fluctus::core {

/// What the policy currently wants to happen with the dragged item.
enum class DragIntent : std::uint8_t {
    /// Drop here means "reorder", i.e. today's behaviour.
    Reorder,
    /// Pointer is on the near side of the target but outside the centre zone:
    /// do nothing yet, so the neighbour does not run away before the pointer
    /// reaches its centre.
    Wait,
    /// Pointer rests inside the centre zone; the dwell timer is running.
    Arming,
    /// The dwell completed on the same target: a drop would create a stack.
    Ready,
};

/// Tunables for DragIntentPolicy. All fields are clamped by update().
struct DragIntentParams {
    /// When false, App targets always give Reorder (today's behaviour).
    bool enabled = false;
    /// Full width of the centre zone as a fraction of the slot width: 0.4
    /// means the middle 40% of the target slot, centred on the slot.
    /// Clamped to [0, 1.0].
    double centerZone = 0.4;
    /// Fraction of the slot width beyond which the pointer must leave before
    /// Arming/Ready is dropped again (hysteresis against edge flicker).
    /// Must be >= centerZone; a smaller value is clamped up to it.
    /// No upper clamp.
    double exitZone = 0.5;
    /// How long the pointer must stay inside the centre zone, in milliseconds.
    /// Matches stackDwellMs in TaskDelegate.qml. Clamped to >= 0.
    int dwellMs = 350;
};

/// One policy update: where the pointer is relative to one target slot.
struct DragIntentInput {
    /// What kind of slot the pointer is over.
    enum class TargetKind : std::uint8_t { None, Self, App, Stack };

    TargetKind targetKind = TargetKind::None;
    /// Storage id of the target slot; empty when there is no target.
    std::string targetId;
    /// Pointer offset from the target slot's centre in slot widths,
    /// -0.5 (left edge) to +0.5 (right edge). Negative = lower-index side.
    double pointerOffset = 0.0;
    /// True when the drag approaches the target from the lower-index side.
    bool approachesFromLowerIndex = false;
    /// Current time in milliseconds, monotonic as far as the caller knows.
    std::int64_t nowMs = 0;
};

/// Stateful policy: call update() once per pointer move with the current
/// params and input, and act on the returned intent. The policy only advances
/// when update() is called, so a caller needs a timer tick while the pointer
/// rests still to reach Ready. reset() clears all state.
class DragIntentPolicy {
public:
    DragIntentPolicy() = default;

    /// Evaluate one update and return the intent. Never throws; invalid
    /// params are clamped instead of rejected.
    [[nodiscard]] DragIntent update(const DragIntentParams &params,
                                    const DragIntentInput &input);

    /// Forget all state: the next update starts from a clean slate.
    void reset();

private:
    bool m_armed = false;
    std::string m_targetId;
    std::int64_t m_dwellStartMs = 0;
};

} // namespace fluctus::core