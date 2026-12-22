// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/PinEntry.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace fluctus::core {

std::string_view storedLauncherUrl(std::string_view entry) {
    if (!entry.starts_with('[')) {
        return entry;
    }
    const std::size_t newline = entry.find('\n');
    if (newline == std::string_view::npos) {
        return entry;
    }
    return entry.substr(newline + 1);
}

std::optional<std::string> findPinEntry(const std::vector<std::string> &launchers,
                                        std::string_view tileUrl, const LauncherResolver &resolve) {
    if (tileUrl.empty()) {
        return std::nullopt;
    }
    std::optional<std::string> found;
    for (const std::string &launcher : launchers) {
        const std::string_view stored = storedLauncherUrl(launcher);
        if (resolve(stored) != tileUrl) {
            continue;
        }
        if (found) {
            return std::nullopt;
        }
        found = std::string(stored);
    }
    return found;
}

std::vector<std::string> uniquePinUrls(const std::vector<std::string> &launchers,
                                       const LauncherResolver &resolve) {
    std::vector<std::pair<std::string, bool>> counts;
    for (const std::string &launcher : launchers) {
        const std::string resolved = resolve(storedLauncherUrl(launcher));
        if (resolved.empty()) {
            continue;
        }
        const auto existing = std::ranges::find_if(counts,
                                                   [&resolved](const std::pair<std::string, bool> &entry) {
                                                       return entry.first == resolved;
                                                   });
        if (existing == counts.end()) {
            counts.emplace_back(resolved, true);
        } else {
            existing->second = false;
        }
    }
    std::vector<std::string> result;
    for (const std::pair<std::string, bool> &entry : counts) {
        if (entry.second) {
            result.push_back(entry.first);
        }
    }
    return result;
}

} // namespace fluctus::core
