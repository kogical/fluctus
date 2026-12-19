// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/PacmanLogParser.hpp"

#include <algorithm>
#include <array>

namespace fluctus::updater::core {

namespace {

constexpr std::array<std::string_view, 12> kCoreRebootPackages = {
    "systemd",
    "glibc",
    "dbus-broker",
    "dbus",
    "amd-ucode",
    "intel-ucode",
    "nvidia",
    "nvidia-open",
    "nvidia-dkms",
    "nvidia-utils",
    "linux-firmware",
    "linux",
};

[[nodiscard]] bool isTrackedRebootPackage(std::string_view pkg) noexcept {
    if (pkg.empty() || pkg.ends_with("-headers") || pkg.ends_with("-docs")) {
        return false;
    }
    if (std::ranges::find(kCoreRebootPackages, pkg) != kCoreRebootPackages.end()) {
        return true;
    }
    return pkg.starts_with("linux-") || pkg.starts_with("nvidia-");
}

[[nodiscard]] std::string_view extractAlpmPackageName(std::string_view body, std::string_view marker) noexcept {
    const std::size_t idx = body.find(marker);
    if (idx == std::string_view::npos) {
        return {};
    }
    std::string_view rest = body.substr(idx + marker.size());
    while (!rest.empty() && rest.front() == ' ') {
        rest.remove_prefix(1);
    }
    const std::size_t sp = rest.find(' ');
    if (sp != std::string_view::npos) {
        rest = rest.substr(0, sp);
    }
    return rest;
}

[[nodiscard]] bool parseDigits(std::string_view sv, int &out) noexcept {
    if (sv.empty()) {
        return false;
    }
    int val = 0;
    for (char ch : sv) {
        if (ch < '0' || ch > '9') {
            return false;
        }
        val = val * 10 + (ch - '0');
    }
    out = val;
    return true;
}

/// Howard Hinnant's civil-to-days algorithm (days since 1970-01-01).
[[nodiscard]] constexpr std::int64_t daysFromCivil(int year, unsigned month, unsigned day) noexcept {
    year -= month <= 2 ? 1 : 0;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const auto yoe = static_cast<unsigned>(year - era * 400);
    const unsigned doy = (153U * (month + (month > 2 ? static_cast<unsigned>(-3) : 9U)) + 2U) / 5U + day - 1U;
    const unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
    return static_cast<std::int64_t>(era) * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

[[nodiscard]] bool isAurUpgradeCommand(std::string_view line) noexcept {
    if (line.find("Running 'pacman") == std::string_view::npos) {
        return false;
    }
    const bool isUpgradeFlag = line.find(" --upgrade ") != std::string_view::npos
        || line.find(" -U ") != std::string_view::npos;
    if (!isUpgradeFlag) {
        return false;
    }
    return line.find("/paru/") != std::string_view::npos
        || line.find("/yay/") != std::string_view::npos
        || line.find("/aur/") != std::string_view::npos;
}

} // namespace

std::optional<std::int64_t> parsePacmanTimestampUtc(std::string_view ts) noexcept {
    // Expected: YYYY-MM-DDTHH:MM:SS(+/-HHMM | +/-HH:MM | Z)
    if (ts.size() < 20) {
        return std::nullopt;
    }
    if (ts[4] != '-' || ts[7] != '-' || (ts[10] != 'T' && ts[10] != ' ')
        || ts[13] != ':' || ts[16] != ':') {
        return std::nullopt;
    }

    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    if (!parseDigits(ts.substr(0, 4), year)
        || !parseDigits(ts.substr(5, 2), month)
        || !parseDigits(ts.substr(8, 2), day)
        || !parseDigits(ts.substr(11, 2), hour)
        || !parseDigits(ts.substr(14, 2), minute)
        || !parseDigits(ts.substr(17, 2), second)) {
        return std::nullopt;
    }

    if (month < 1 || month > 12 || day < 1 || day > 31
        || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60) {
        return std::nullopt;
    }

    int tzOffsetSeconds = 0;
    const std::string_view tz = ts.substr(19);
    if (tz == "Z" || tz == "z") {
        tzOffsetSeconds = 0;
    } else if (tz.size() == 5 && (tz[0] == '+' || tz[0] == '-')) {
        int tzHour = 0;
        int tzMin = 0;
        if (!parseDigits(tz.substr(1, 2), tzHour) || !parseDigits(tz.substr(3, 2), tzMin)) {
            return std::nullopt;
        }
        const int sign = tz[0] == '-' ? -1 : 1;
        tzOffsetSeconds = sign * (tzHour * 3600 + tzMin * 60);
    } else if (tz.size() == 6 && (tz[0] == '+' || tz[0] == '-') && tz[3] == ':') {
        int tzHour = 0;
        int tzMin = 0;
        if (!parseDigits(tz.substr(1, 2), tzHour) || !parseDigits(tz.substr(4, 2), tzMin)) {
            return std::nullopt;
        }
        const int sign = tz[0] == '-' ? -1 : 1;
        tzOffsetSeconds = sign * (tzHour * 3600 + tzMin * 60);
    } else {
        return std::nullopt;
    }

    const std::int64_t days = daysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
    const std::int64_t localSeconds = days * 86400
        + static_cast<std::int64_t>(hour) * 3600
        + static_cast<std::int64_t>(minute) * 60
        + static_cast<std::int64_t>(second);
    return localSeconds - tzOffsetSeconds;
}

PacmanLogChunkResult parsePacmanLogChunk(std::string_view text, PacmanLogState &state) {
    PacmanLogChunkResult chunk{};

    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        pos = end < text.size() ? end + 1 : text.size();

        if (line.size() < 26 || line.front() != '[') {
            continue;
        }
        const std::size_t closeBracket = line.find(']');
        if (closeBracket == std::string_view::npos) {
            continue;
        }
        const auto tsOpt = parsePacmanTimestampUtc(line.substr(1, closeBracket - 1));
        if (!tsOpt.has_value()) {
            continue;
        }
        const std::int64_t ts = *tsOpt;
        const std::string_view body = line.substr(closeBracket + 1);

        if (body.find("[PACMAN] starting full system upgrade") != std::string_view::npos) {
            state.lastFullUpgradeStartUtc = std::max(state.lastFullUpgradeStartUtc, ts);
            state.fullUpgradePending = true;
            state.currentTransactionUpgrades = 0;
            chunk.sawFullUpgradeStart = true;
            chunk.latestEventUtc = std::max(chunk.latestEventUtc, ts);
        } else if (body.find("[PACMAN] ") != std::string_view::npos && isAurUpgradeCommand(body)) {
            state.lastAurUpgradeUtc = std::max(state.lastAurUpgradeUtc, ts);
            chunk.sawAurUpgrade = true;
            chunk.latestEventUtc = std::max(chunk.latestEventUtc, ts);
        } else if (body.find("[PACMAN] Running '") != std::string_view::npos) {
            // A new pacman command started before any ALPM transaction ran for the previous -Syu.
            state.fullUpgradePending = false;
            state.currentTransactionUpgrades = 0;
        } else if (body.find("[ALPM] transaction started") != std::string_view::npos) {
            state.currentTransactionUpgrades = 0;
            chunk.sawTransactionStarted = true;
            chunk.latestEventUtc = std::max(chunk.latestEventUtc, ts);
        } else if (const std::string_view upgradedPkg = extractAlpmPackageName(body, "[ALPM] upgraded "); !upgradedPkg.empty()) {
            ++state.currentTransactionUpgrades;
            ++chunk.upgradedInChunk;
            chunk.upgradedPackages.emplace_back(upgradedPkg);
            chunk.latestEventUtc = std::max(chunk.latestEventUtc, ts);
            if (isTrackedRebootPackage(upgradedPkg)) {
                auto &prev = state.lastUpgradedByPackage[std::string(upgradedPkg)];
                prev = std::max(prev, ts);
            }
        } else if (const std::string_view installedPkg = extractAlpmPackageName(body, "[ALPM] installed "); !installedPkg.empty()) {
            chunk.upgradedPackages.emplace_back(installedPkg);
            chunk.latestEventUtc = std::max(chunk.latestEventUtc, ts);
        } else if (const std::string_view reinstalledPkg = extractAlpmPackageName(body, "[ALPM] reinstalled "); !reinstalledPkg.empty()) {
            chunk.upgradedPackages.emplace_back(reinstalledPkg);
            chunk.latestEventUtc = std::max(chunk.latestEventUtc, ts);
            if (isTrackedRebootPackage(reinstalledPkg)) {
                auto &prev = state.lastUpgradedByPackage[std::string(reinstalledPkg)];
                prev = std::max(prev, ts);
            }
        } else if (body.find("[ALPM] transaction completed") != std::string_view::npos) {
            state.lastTransactionCompletedUtc = std::max(state.lastTransactionCompletedUtc, ts);
            if (state.fullUpgradePending) {
                state.lastCompletedFullUpgradeUtc = std::max(state.lastCompletedFullUpgradeUtc, ts);
                state.lastUpgradedCount = state.currentTransactionUpgrades;
                state.fullUpgradePending = false;
            }
            state.currentTransactionUpgrades = 0;
            chunk.sawTransactionCompleted = true;
            chunk.latestEventUtc = std::max(chunk.latestEventUtc, ts);
        }
    }

    return chunk;
}

std::string parsePacmanCachePackageName(std::string_view filename, bool &isDownloadingPart) {
    isDownloadingPart = false;
    if (filename.ends_with(".sig")) {
        return {};
    }
    if (filename.ends_with(".part")) {
        isDownloadingPart = true;
        filename.remove_suffix(5);
    }
    const std::size_t pkgExt = filename.find(".pkg.tar");
    if (pkgExt == std::string_view::npos) {
        return {};
    }
    std::string_view stem = filename.substr(0, pkgExt);
    // Strip "-<arch>", "-<pkgrel>", "-<pkgver>" from the right.
    for (int i = 0; i < 3; ++i) {
        const std::size_t dash = stem.rfind('-');
        if (dash == std::string_view::npos || dash == 0) {
            return {};
        }
        stem = stem.substr(0, dash);
    }
    return std::string(stem);
}

RebootStatus detectRebootRequired(
    std::string_view runningRelease,
    bool runningKernelModulesPresent,
    std::string_view runningKernelPkgbase,
    std::int64_t bootUtc,
    const PacmanLogState &logState
) {
    RebootStatus status;
    auto addReason = [&status](std::string_view reason) {
        if (std::ranges::find(status.reasons, reason) == status.reasons.end()) {
            status.reasons.emplace_back(reason);
        }
    };

    if (!runningRelease.empty() && !runningKernelModulesPresent) {
        addReason("Kernel");
    }

    if (bootUtc > 0) {
        auto upgradedAfterBoot = [&logState, bootUtc](std::string_view pkg) -> bool {
            const auto it = logState.lastUpgradedByPackage.find(std::string(pkg));
            return it != logState.lastUpgradedByPackage.end() && it->second > bootUtc;
        };

        if (!runningKernelPkgbase.empty() && upgradedAfterBoot(runningKernelPkgbase)) {
            addReason("Kernel");
        }
        if (upgradedAfterBoot("systemd")) {
            addReason("systemd");
        }
        if (upgradedAfterBoot("glibc")) {
            addReason("glibc");
        }
        if (upgradedAfterBoot("dbus-broker") || upgradedAfterBoot("dbus")) {
            addReason("D-Bus");
        }
        if (upgradedAfterBoot("amd-ucode") || upgradedAfterBoot("intel-ucode")) {
            addReason("CPU microcode");
        }

        bool nvidiaUpdated = upgradedAfterBoot("nvidia")
            || upgradedAfterBoot("nvidia-open")
            || upgradedAfterBoot("nvidia-dkms")
            || upgradedAfterBoot("nvidia-utils");
        if (!nvidiaUpdated && !runningKernelPkgbase.empty()) {
            const std::string kernelNvidiaPrefix = std::string(runningKernelPkgbase) + "-nvidia";
            for (const auto &[pkg, ts] : logState.lastUpgradedByPackage) {
                if (ts > bootUtc && pkg.starts_with(kernelNvidiaPrefix)) {
                    nvidiaUpdated = true;
                    break;
                }
            }
        }
        if (nvidiaUpdated) {
            addReason("NVIDIA driver");
        }
        if (upgradedAfterBoot("linux-firmware")) {
            addReason("firmware");
        }
    }

    status.required = !status.reasons.empty();
    if (status.reasons.size() == 1) {
        status.summary = status.reasons[0] + " updated";
    } else if (status.reasons.size() == 2) {
        status.summary = status.reasons[0] + " & " + status.reasons[1] + " updated";
    } else if (status.reasons.size() > 2) {
        status.summary = status.reasons[0] + ", " + status.reasons[1] + " & "
            + std::to_string(status.reasons.size() - 2) + " more updated";
    }
    return status;
}

} // namespace fluctus::updater::core
