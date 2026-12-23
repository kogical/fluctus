// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/DragIntentPolicy.hpp"

#include <algorithm>
#include <cmath>

namespace fluctus::core {
namespace {

/// Clamp the params into a sane range so no caller can wedge the policy.
DragIntentParams clampParams(const DragIntentParams &params)
{
    DragIntentParams clamped = params;
    clamped.centerZone = std::clamp(clamped.centerZone, 0.0, 1.0);
    // The exit zone must enclose the centre zone, otherwise Arming could be
    // dropped the instant it starts and the hysteresis would flicker.
    clamped.exitZone = std::max(clamped.exitZone, clamped.centerZone);
    clamped.dwellMs = std::max(clamped.dwellMs, 0);
    return clamped;
}

} // namespace

DragIntent DragIntentPolicy::update(const DragIntentParams &rawParams,
                                    const DragIntentInput &input)
{
    const DragIntentParams params = clampParams(rawParams);

    // Only live App targets can arm a stack. Stack, Self and None keep the
    // existing reorder path untouched, and any dwell in progress is abandoned.
    if (input.targetKind != DragIntentInput::TargetKind::App) {
        reset();
        return DragIntent::Reorder;
    }

    // Disabled: today's behaviour, byte for byte.
    if (!params.enabled) {
        reset();
        return DragIntent::Reorder;
    }

    // Which half of the slot is the pointer on? Negative offsets are the
    // lower-index side, positive the higher-index side.
    const bool onLowerIndexSide = input.pointerOffset < 0.0;
    const bool nearSide = input.approachesFromLowerIndex ? onLowerIndexSide : !onLowerIndexSide;

    // centerZone and exitZone are fractions of the slot width, so the zone
    // boundaries are half of them: 0.4 means the middle 40% of the slot.
    const double distance = std::abs(input.pointerOffset);
    const bool insideCentreZone = distance <= params.centerZone / 2.0;
    const bool insideExitZone = distance <= params.exitZone / 2.0;

    if (m_armed) {
        // Changing target resets the dwell: the new slot gets its own timer.
        if (input.targetId != m_targetId) {
            reset();
            return DragIntent::Wait;
        }
        // Hysteresis: stay Arming/Ready until the pointer leaves exitZone.
        if (insideExitZone) {
            const std::int64_t elapsed = input.nowMs - m_dwellStartMs;
            return elapsed >= params.dwellMs ? DragIntent::Ready : DragIntent::Arming;
        }
        // Left the exit zone: fall through to re-evaluate from scratch.
        reset();
    }

    // Inside the centre zone on either side: arm, and be Ready at once when
    // there is no dwell to wait out.
    if (insideCentreZone) {
        m_armed = true;
        m_targetId = input.targetId;
        m_dwellStartMs = input.nowMs;
        return params.dwellMs == 0 ? DragIntent::Ready : DragIntent::Arming;
    }

    // Near side but outside the centre zone: wait so the neighbour does not
    // run away before the pointer reaches its centre. Far side: reorder.
    return nearSide ? DragIntent::Wait : DragIntent::Reorder;
}

void DragIntentPolicy::reset()
{
    m_armed = false;
    m_targetId.clear();
    m_dwellStartMs = 0;
}

} // namespace fluctus::core
