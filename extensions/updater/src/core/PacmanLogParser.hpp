// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/UpdaterTypes.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fluctus::updater::core {

struct PacmanLogState {
    /// Timestamp (UTC epoch seconds) of the most recent `[PACMAN] starting full system upgrade`.
    std::int64_t lastFullUpgradeStartUtc{0};
    /// Timestamp (UTC epoch seconds) of the most recent `[ALPM] transaction completed`.
    std::int64_t lastTransactionCompletedUtc{0};
    /// Timestamp (UTC epoch seconds) of the most recent full upgrade that completed a transaction
    /// (or ran without being followed by an unrelated transaction before completion).
    std::int64_t lastCompletedFullUpgradeUtc{0};
    /// Timestamp (UTC epoch seconds) of the most recent AUR package install/upgrade via pacman -U.
    std::int64_t lastAurUpgradeUtc{0};
    /// Number of `[ALPM] upgraded` entries in the latest completed transaction.
    int lastUpgradedCount{0};
    /// Latest UTC timestamp each reboot-relevant package was upgraded or installed.
    std::map<std::string, std::int64_t> lastUpgradedByPackage;
    /// Internal parser state for incremental tailing across chunks.
    bool fullUpgradePending{false};
    int currentTransactionUpgrades{0};
};

struct PacmanLogChunkResult {
    bool sawFullUpgradeStart{false};
    bool sawTransactionStarted{false};
    bool sawTransactionCompleted{false};
    bool sawAurUpgrade{false};
    std::int64_t latestEventUtc{0};
    int upgradedInChunk{0};
    /// Package names from `[ALPM] upgraded|installed|reinstalled <pkg>` lines seen in this chunk.
    std::vector<std::string> upgradedPackages;
};

/// Parses a pacman log timestamp like `2026-12-13T09:19:36+0100` (or `Z`, or `+01:00`) into UTC
/// epoch seconds using pure calendar math (locale- and TZ-independent).
[[nodiscard]] std::optional<std::int64_t> parsePacmanTimestampUtc(std::string_view ts) noexcept;

/// Feeds a chunk of lines from `/var/log/pacman.log` into `state`. Works identically whether called
/// once on the entire file or incrementally on appended tail chunks.
[[nodiscard]] PacmanLogChunkResult parsePacmanLogChunk(std::string_view text, PacmanLogState &state);

/// Extracts the Arch package name from a `/var/cache/pacman/pkg/` filename such as
/// `linux-cachyos-eac-7.3.8-1-x86_64.pkg.tar.zst.part` -> `linux-cachyos-eac`.
/// Sets `isDownloadingPart = true` when the file ends in `.part`.
[[nodiscard]] std::string parsePacmanCachePackageName(std::string_view filename, bool &isDownloadingPart);

/// Determines whether a reboot is waiting based on the currently running kernel and core packages
/// upgraded after `bootUtc`. Pure, unprivileged, and safe for multi-kernel Arch setups.
[[nodiscard]] RebootStatus detectRebootRequired(
    std::string_view runningRelease,
    bool runningKernelModulesPresent,
    std::string_view runningKernelPkgbase,
    std::int64_t bootUtc,
    const PacmanLogState &logState
);

/// Effective last pacman update timestamp (prefers completed full upgrade; falls back to full
/// upgrade start when pacman ran `-Syu` and found nothing to do).
[[nodiscard]] constexpr std::int64_t effectiveLastPacmanUpdateUtc(const PacmanLogState &state) noexcept {
    if (state.lastFullUpgradeStartUtc >= state.lastCompletedFullUpgradeUtc && state.lastFullUpgradeStartUtc > 0) {
        return state.lastFullUpgradeStartUtc;
    }
    return state.lastCompletedFullUpgradeUtc;
}

} // namespace fluctus::updater::core
