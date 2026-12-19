// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/MascotPack.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace fluctus::updater::core {

namespace {

constexpr std::array<Mood, 7> fallbackOrderFor(Mood mood) noexcept {
    switch (mood) {
    case Mood::Updating:
        return {Mood::Updating, Mood::Celebrating, Mood::Happy, Mood::Curious, Mood::Bored, Mood::Sad, Mood::Dramatic};
    case Mood::Celebrating:
        return {Mood::Celebrating, Mood::Happy, Mood::Updating, Mood::Curious, Mood::Bored, Mood::Sad, Mood::Dramatic};
    case Mood::Happy:
        return {Mood::Happy, Mood::Celebrating, Mood::Curious, Mood::Updating, Mood::Bored, Mood::Sad, Mood::Dramatic};
    case Mood::Curious:
        return {Mood::Curious, Mood::Happy, Mood::Bored, Mood::Sad, Mood::Dramatic, Mood::Celebrating, Mood::Updating};
    case Mood::Bored:
        return {Mood::Bored, Mood::Curious, Mood::Sad, Mood::Dramatic, Mood::Happy, Mood::Celebrating, Mood::Updating};
    case Mood::Sad:
        return {Mood::Sad, Mood::Dramatic, Mood::Bored, Mood::Curious, Mood::Happy, Mood::Celebrating, Mood::Updating};
    case Mood::Dramatic:
        return {Mood::Dramatic, Mood::Sad, Mood::Bored, Mood::Curious, Mood::Happy, Mood::Celebrating, Mood::Updating};
    }
    return {Mood::Happy, Mood::Curious, Mood::Bored, Mood::Sad, Mood::Dramatic, Mood::Celebrating, Mood::Updating};
}

[[nodiscard]] std::string_view defaultQuip(Mood mood) noexcept {
    switch (mood) {
    case Mood::Updating:
        return "Nom nom... digesting fresh packages!";
    case Mood::Celebrating:
        return "So shiny and up to date! Thank you!";
    case Mood::Happy:
        return "Everything is fresh. Good human.";
    case Mood::Curious:
        return "Psst... a few shiny updates just arrived.";
    case Mood::Bored:
        return "Still waiting on those updates... no pressure (some pressure).";
    case Mood::Sad:
        return "Your packages are getting lonely and stale...";
    case Mood::Dramatic:
        return "Too many updates! I'm fading away — run paru already!";
    }
    return "System status checked.";
}

[[nodiscard]] bool endsWithIgnoreCase(std::string_view text, std::string_view suffix) noexcept {
    if (text.size() < suffix.size()) {
        return false;
    }
    const std::string_view tail = text.substr(text.size() - suffix.size());
    for (std::size_t i = 0; i < suffix.size(); ++i) {
        const auto a = static_cast<unsigned char>(tail[i]);
        const auto b = static_cast<unsigned char>(suffix[i]);
        if (std::tolower(a) != std::tolower(b)) {
            return false;
        }
    }
    return true;
}

} // namespace

std::string resolveSpritePath(const MascotPack &pack, Mood mood) {
    for (const Mood candidate : fallbackOrderFor(mood)) {
        if (const auto it = pack.sprites.find(candidate); it != pack.sprites.end() && !it->second.empty()) {
            return it->second;
        }
    }
    return {};
}

std::string resolveQuip(const MascotPack &pack, Mood mood, std::size_t seed) {
    for (const Mood candidate : fallbackOrderFor(mood)) {
        if (const auto it = pack.quips.find(candidate); it != pack.quips.end() && !it->second.empty()) {
            return it->second[seed % it->second.size()];
        }
    }
    return std::string(defaultQuip(mood));
}

std::string resolveHeadline(const MascotPack &pack, Mood mood, std::size_t seed) {
    if (const auto it = pack.headlines.find(mood); it != pack.headlines.end() && !it->second.empty()) {
        return it->second[seed % it->second.size()];
    }
    return {};
}

std::string resolveRebootSpritePath(const MascotPack &pack, Mood fallbackMood) {
    if (!pack.rebootSprite.empty()) {
        return pack.rebootSprite;
    }
    return resolveSpritePath(pack, fallbackMood);
}

std::string resolveRebootQuip(const MascotPack &pack, std::size_t seed) {
    if (!pack.rebootQuips.empty()) {
        return pack.rebootQuips[seed % pack.rebootQuips.size()];
    }
    return "Fresh updates are in! Restart when you're ready to activate them.";
}

std::string resolveRebootHeadline(const MascotPack &pack, std::size_t seed) {
    if (!pack.rebootHeadlines.empty()) {
        return pack.rebootHeadlines[seed % pack.rebootHeadlines.size()];
    }
    return {};
}

std::string resolvePackColor(const MascotPack &pack, std::string_view key) {
    if (const auto it = pack.colors.find(std::string(key)); it != pack.colors.end()) {
        return it->second;
    }
    return {};
}

std::string resolvePackLabel(const MascotPack &pack, std::string_view key) {
    if (const auto it = pack.labels.find(std::string(key)); it != pack.labels.end()) {
        return it->second;
    }
    return {};
}

std::string extractUpdateRunnerLabel(std::string_view command) {
    auto trim = [](std::string_view sv) noexcept {
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\n')) {
            sv.remove_prefix(1);
        }
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\n')) {
            sv.remove_suffix(1);
        }
        return sv;
    };

    std::vector<std::string> tools;
    std::size_t pos = 0;
    while (pos < command.size()) {
        std::size_t sep = command.size();
        for (const std::string_view delim : {"&&", "||", ";"}) {
            if (const std::size_t idx = command.find(delim, pos); idx != std::string_view::npos && idx < sep) {
                sep = idx;
            }
        }
        std::string_view segment = trim(command.substr(pos, sep - pos));
        pos = sep;
        if (pos < command.size()) {
            pos += (command[pos] == ';') ? 1 : 2;
        }

        // Skip leading wrappers like `sudo`, `doas`, `env`, or `VAR=val`.
        while (!segment.empty()) {
            const std::size_t sp = segment.find_first_of(" \t");
            std::string_view token = sp == std::string_view::npos ? segment : segment.substr(0, sp);
            const std::size_t slash = token.rfind('/');
            if (slash != std::string_view::npos && slash + 1 < token.size()) {
                token = token.substr(slash + 1);
            }
            if (token == "sudo" || token == "doas" || token == "env" || token.find('=') != std::string_view::npos) {
                segment = sp == std::string_view::npos ? std::string_view{} : trim(segment.substr(sp + 1));
                continue;
            }
            if (!token.empty()) {
                const std::string tool(token);
                if (std::ranges::find(tools, tool) == tools.end()) {
                    tools.push_back(tool);
                }
            }
            break;
        }
    }

    if (tools.empty()) {
        return "terminal";
    }
    std::string out = tools[0];
    for (std::size_t i = 1; i < tools.size() && i < 3; ++i) {
        out += " & ";
        out += tools[i];
    }
    return out;
}

bool isAnimatedSpritePath(std::string_view path) noexcept {
    return endsWithIgnoreCase(path, ".gif") || endsWithIgnoreCase(path, ".webp");
}

bool isSafeRelativePackPath(std::string_view relPath) noexcept {
    if (relPath.empty() || relPath.front() == '/' || relPath.front() == '\\') {
        return false;
    }
    std::size_t pos = 0;
    while (pos < relPath.size()) {
        std::size_t slash = relPath.find_first_of("/\\", pos);
        if (slash == std::string_view::npos) {
            slash = relPath.size();
        }
        const std::string_view segment = relPath.substr(pos, slash - pos);
        if (segment == "..") {
            return false;
        }
        pos = slash < relPath.size() ? slash + 1 : relPath.size();
    }
    return true;
}

} // namespace fluctus::updater::core
