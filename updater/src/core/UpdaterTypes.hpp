// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace fluctus::updater::core {

enum class PackageSource : std::uint8_t {
    Pacman = 0,
    Aur = 1,
    Flatpak = 2,
};

enum class Severity : std::uint8_t {
    None = 0,
    Low = 1,
    Medium = 2,
    High = 3,
    Critical = 4,
};

enum class Mood : std::uint8_t {
    Updating = 0,
    Celebrating = 1,
    Happy = 2,
    Curious = 3,
    Bored = 4,
    Sad = 5,
    Dramatic = 6,
};

enum class PackageInstallState : std::uint8_t {
    Idle = 0,
    Queued = 1,
    Downloading = 2,
    Installing = 3,
    Installed = 4,
};

struct RebootStatus {
    bool required{false};
    std::vector<std::string> reasons;
    std::string summary;
};

struct PendingPackage {
    std::string name;
    std::string oldVersion;
    std::string newVersion;
    PackageSource source{PackageSource::Pacman};
    bool isExplicit{false};
    bool isDesktopApp{false};
    bool isCliTool{false};
    bool isVip{false};
    std::string groupName;
    Severity cveSeverity{Severity::None};
    std::vector<std::string> cveIds;
};

struct SecurityAdvisory {
    std::string name;
    std::vector<std::string> packages;
    std::vector<std::string> cveIds;
    Severity severity{Severity::None};
    std::string status;
    std::string affectedVersion;
    std::string fixedVersion;
    std::string type;
};

struct UpdateEntry {
    std::string title;
    std::string oldVersion;
    std::string newVersion;
    PackageSource source{PackageSource::Pacman};
    int collapsedCount{1};
    std::vector<std::string> memberPackages;
    Severity cveSeverity{Severity::None};
    std::vector<std::string> cveIds;
    bool isSecurityFix{false};
    bool isUpstreamBump{true};
    bool isVip{false};
    PackageInstallState installState{PackageInstallState::Idle};
};

struct FilterResult {
    std::vector<UpdateEntry> notableEntries;
    int totalPending{0};
    int pacmanCount{0};
    int aurCount{0};
    int flatpakCount{0};
    int hiddenLibraryCount{0};
    int criticalCveCount{0};
    int highCveCount{0};
    int totalCveCount{0};
};

struct MoodThresholds {
    int curiousDays{2};
    int boredDays{5};
    int sadDays{10};
    int dramaticDays{21};
    int curiousPackages{5};
    int boredPackages{25};
    int sadPackages{75};
    int circuitBreakerTotal{200};
    int circuitBreakerNotable{30};
    int celebrationHours{4};
    bool dramaticOnCriticalCve{true};
};

struct MoodInput {
    bool isUpdatingNow{false};
    std::int64_t nowUtc{0};
    std::int64_t lastUpdateUtc{0};
    int totalPending{0};
    int notablePending{0};
    int criticalCveCount{0};
    int highCveCount{0};
};

struct MoodSnapshot {
    Mood mood{Mood::Happy};
    bool circuitBreakerTripped{false};
    int daysSinceLastUpdate{-1};
    int totalPending{0};
    int notablePending{0};
    int criticalCveCount{0};
    int highCveCount{0};
    std::string reason;
};

struct MascotPack {
    std::string id;
    std::string name;
    std::string author;
    std::string version;
    std::string description;
    std::string baseDir;
    bool pixelArt{false};
    bool isBuiltIn{false};
    std::map<Mood, std::string> sprites;
    std::map<Mood, std::vector<std::string>> quips;
    std::map<Mood, std::vector<std::string>> headlines;
    /// Optional dedicated overrides when a reboot is waiting after an update.
    std::string rebootSprite;
    std::vector<std::string> rebootQuips;
    std::vector<std::string> rebootHeadlines;
    /// Optional hex color overrides keyed by mood (`updating`, `happy`, ...), `reboot`, `shimmer`, `ripple`.
    std::map<std::string, std::string> colors;
    /// Optional UI text overrides (`title`, `updateButton`, `rebootButton`, `queued`, `downloading`, `installing`, `installed`).
    std::map<std::string, std::string> labels;
    /// Non-fatal format/decoding warnings for sprites this system's Qt image plugins cannot display.
    std::vector<std::string> unsupportedSpriteWarnings;
};

[[nodiscard]] constexpr std::string_view moodKey(Mood mood) noexcept {
    switch (mood) {
    case Mood::Updating:
        return "updating";
    case Mood::Celebrating:
        return "celebrating";
    case Mood::Happy:
        return "happy";
    case Mood::Curious:
        return "curious";
    case Mood::Bored:
        return "bored";
    case Mood::Sad:
        return "sad";
    case Mood::Dramatic:
        return "dramatic";
    }
    return "happy";
}

[[nodiscard]] constexpr std::string_view moodDisplayName(Mood mood) noexcept {
    switch (mood) {
    case Mood::Updating:
        return "Updating";
    case Mood::Celebrating:
        return "Celebrating";
    case Mood::Happy:
        return "Happy";
    case Mood::Curious:
        return "Curious";
    case Mood::Bored:
        return "Bored";
    case Mood::Sad:
        return "Sad";
    case Mood::Dramatic:
        return "Dramatic";
    }
    return "Happy";
}

[[nodiscard]] constexpr std::string_view severityDisplayName(Severity severity) noexcept {
    switch (severity) {
    case Severity::None:
        return "None";
    case Severity::Low:
        return "Low";
    case Severity::Medium:
        return "Medium";
    case Severity::High:
        return "High";
    case Severity::Critical:
        return "Critical";
    }
    return "None";
}

[[nodiscard]] constexpr std::string_view sourceDisplayName(PackageSource source) noexcept {
    switch (source) {
    case PackageSource::Pacman:
        return "Pacman";
    case PackageSource::Aur:
        return "AUR";
    case PackageSource::Flatpak:
        return "Flatpak";
    }
    return "Pacman";
}

[[nodiscard]] constexpr std::string_view installStateDisplayName(PackageInstallState state) noexcept {
    switch (state) {
    case PackageInstallState::Idle:
        return "";
    case PackageInstallState::Queued:
        return "Queued";
    case PackageInstallState::Downloading:
        return "Downloading";
    case PackageInstallState::Installing:
        return "Installing";
    case PackageInstallState::Installed:
        return "Installed";
    }
    return "";
}

[[nodiscard]] Severity parseSeverity(std::string_view text) noexcept;
[[nodiscard]] bool parseMoodKey(std::string_view key, Mood &out) noexcept;

} // namespace fluctus::updater::core
