// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/UpdaterTypes.hpp"

namespace fluctus::updater::core {

/// Pure state machine computing the mascot mood, staleness days, and circuit-breaker status.
[[nodiscard]] MoodSnapshot evaluateMood(
    const MoodInput &input,
    const MoodThresholds &thresholds = {}
);

} // namespace fluctus::updater::core
