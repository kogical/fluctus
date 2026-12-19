// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/MoodEngine.hpp"

#include <algorithm>
#include <string>

namespace fluctus::updater::core {

namespace {

[[nodiscard]] Mood maxMoodSeverity(Mood a, Mood b) noexcept {
    return static_cast<int>(a) >= static_cast<int>(b) ? a : b;
}

} // namespace

MoodSnapshot evaluateMood(const MoodInput &input, const MoodThresholds &thresholds) {
    MoodSnapshot out{};
    out.totalPending = std::max(0, input.totalPending);
    out.notablePending = std::max(0, input.notablePending);
    out.criticalCveCount = std::max(0, input.criticalCveCount);
    out.highCveCount = std::max(0, input.highCveCount);

    std::int64_t elapsedSeconds = -1;
    if (input.lastUpdateUtc > 0 && input.nowUtc >= input.lastUpdateUtc) {
        elapsedSeconds = input.nowUtc - input.lastUpdateUtc;
        out.daysSinceLastUpdate = static_cast<int>(elapsedSeconds / 86400);
    }

    if (input.isUpdatingNow) {
        out.mood = Mood::Updating;
        out.reason = "Update transaction in progress";
        return out;
    }

    if (out.totalPending == 0) {
        const std::int64_t celebrationWindow = static_cast<std::int64_t>(std::max(0, thresholds.celebrationHours)) * 3600;
        if (elapsedSeconds >= 0 && celebrationWindow > 0 && elapsedSeconds <= celebrationWindow) {
            out.mood = Mood::Celebrating;
            out.reason = "Freshly updated!";
        } else {
            out.mood = Mood::Happy;
            out.reason = "System is up to date";
        }
        return out;
    }

    const int cbTotal = std::max(1, thresholds.circuitBreakerTotal);
    const int cbNotable = std::max(1, thresholds.circuitBreakerNotable);
    out.circuitBreakerTripped = (out.totalPending >= cbTotal) || (out.notablePending >= cbNotable);

    if (thresholds.dramaticOnCriticalCve && out.criticalCveCount > 0) {
        out.mood = Mood::Dramatic;
        out.reason = std::to_string(out.criticalCveCount) + " critical CVE fix"
            + (out.criticalCveCount == 1 ? "" : "es") + " waiting";
        return out;
    }

    if (out.circuitBreakerTripped) {
        out.mood = Mood::Dramatic;
        out.reason = std::to_string(out.totalPending)
            + " pending updates — massive backlog, time to update!";
        return out;
    }

    Mood byAge = Mood::Curious;
    if (out.daysSinceLastUpdate >= thresholds.dramaticDays) {
        byAge = Mood::Dramatic;
    } else if (out.daysSinceLastUpdate >= thresholds.sadDays) {
        byAge = Mood::Sad;
    } else if (out.daysSinceLastUpdate >= thresholds.boredDays) {
        byAge = Mood::Bored;
    } else if (out.daysSinceLastUpdate >= thresholds.curiousDays) {
        byAge = Mood::Curious;
    }

    Mood byCount = Mood::Curious;
    if (out.totalPending >= thresholds.sadPackages) {
        byCount = Mood::Sad;
    } else if (out.totalPending >= thresholds.boredPackages) {
        byCount = Mood::Bored;
    } else if (out.totalPending >= thresholds.curiousPackages) {
        byCount = Mood::Curious;
    }

    Mood combined = maxMoodSeverity(byAge, byCount);
    if (out.highCveCount > 0) {
        combined = maxMoodSeverity(combined, Mood::Bored);
    }

    out.mood = combined;
    if (out.highCveCount > 0) {
        out.reason = std::to_string(out.highCveCount) + " high-severity CVE fix"
            + (out.highCveCount == 1 ? "" : "es") + " waiting";
    } else if (out.daysSinceLastUpdate >= thresholds.boredDays) {
        out.reason = std::to_string(out.daysSinceLastUpdate) + " days since last update";
    } else {
        out.reason = std::to_string(out.totalPending) + " pending update"
            + (out.totalPending == 1 ? "" : "s");
    }
    return out;
}

} // namespace fluctus::updater::core
