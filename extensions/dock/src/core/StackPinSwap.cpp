// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/StackPinSwap.hpp"

#include "core/PinEntry.hpp"

#include <cstddef>
#include <utility>

namespace fluctus::core {
namespace {

// The activity prefix is whatever comes before the stored URL (see storedLauncherUrl).
std::size_t activityPrefixLength(std::string_view entry) {
    return entry.size() - storedLauncherUrl(entry).size();
}

} // namespace

std::optional<std::vector<std::string>> swapPinsForStack(const std::vector<std::string> &launchers,
                                                         std::string_view targetUrl,
                                                         std::string_view draggedUrl,
                                                         std::string_view anchorUrl) {
    if (targetUrl.empty() || draggedUrl.empty() || anchorUrl.empty()) {
        return std::nullopt;
    }

    if (targetUrl == draggedUrl) {
        return std::nullopt;
    }

    std::size_t targetCount = 0;
    std::size_t draggedCount = 0;
    bool anchorExists = false;

    for (const auto &entry : launchers) {
        std::string_view entryView(entry);
        std::size_t prefixLen = activityPrefixLength(entryView);
        std::string_view url = entryView.substr(prefixLen);

        if (url == targetUrl) {
            ++targetCount;
        }
        if (url == draggedUrl) {
            ++draggedCount;
        }
        if (url == anchorUrl) {
            anchorExists = true;
        }
    }

    if (targetCount != 1 || draggedCount != 1 || anchorExists) {
        return std::nullopt;
    }

    std::vector<std::string> result;
    result.reserve(launchers.size());

    for (const auto &entry : launchers) {
        std::string_view entryView(entry);
        std::size_t prefixLen = activityPrefixLength(entryView);
        std::string_view url = entryView.substr(prefixLen);

        if (url == draggedUrl) {
            continue;
        }

        if (url == targetUrl) {
            std::string combined;
            combined.reserve(prefixLen + anchorUrl.size());
            combined.append(entryView.substr(0, prefixLen));
            combined.append(anchorUrl);
            result.push_back(std::move(combined));
        } else {
            result.push_back(entry);
        }
    }

    return result;
}

} // namespace fluctus::core
