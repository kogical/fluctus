// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/PackageFilter.hpp"

#include "core/ArchVersion.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <unordered_map>

namespace fluctus::updater::core {

namespace {

constexpr std::array<std::string_view, 18> kVipExact = {
    "linux",
    "systemd",
    "pipewire",
    "wireplumber",
    "wayland",
    "xorg-xwayland",
    "openssh",
    "openssl",
    "glibc",
    "gnupg",
    "sudo",
    "pacman",
    "paru",
    "yay",
    "flatpak",
    "mesa",
    "amd-ucode",
    "intel-ucode",
};

constexpr std::array<std::string_view, 9> kVipPrefixes = {
    "linux-",
    "nvidia",
    "mesa-",
    "vulkan-",
    "kwin",
    "plasma-",
    "docker",
    "firefox",
    "chromium",
};

struct GroupRule {
    std::string_view prefix;
    std::string_view label;
};

constexpr std::array<GroupRule, 8> kGroupRules = {{
    {.prefix = "plasma-", .label = "KDE Plasma"},
    {.prefix = "kf6-", .label = "KDE Frameworks 6"},
    {.prefix = "qt6-", .label = "Qt 6"},
    {.prefix = "gst-plugins-", .label = "GStreamer Plugins"},
    {.prefix = "libreoffice-", .label = "LibreOffice"},
    {.prefix = "texlive-", .label = "TeX Live"},
    {.prefix = "perl-", .label = "Perl Modules"},
    {.prefix = "python-", .label = "Python Packages"},
}};

[[nodiscard]] std::string_view trimWhitespace(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r')) {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] bool isLibraryPrefix(std::string_view name) noexcept {
    return name.starts_with("lib")
        || name.starts_with("lib32-")
        || name.starts_with("python-")
        || name.starts_with("perl-")
        || name.starts_with("haskell-")
        || name.starts_with("mingw-")
        || name.starts_with("r-")
        || name.ends_with("-libs")
        || name.ends_with("-common")
        || name.ends_with("-data")
        || name.ends_with("-headers")
        || name.ends_with("-devel");
}

[[nodiscard]] bool isNotAffectedStatus(std::string_view status) noexcept {
    return status == "Not affected" || status == "not affected";
}

} // namespace

bool isVipPackage(std::string_view name) noexcept {
    if (std::ranges::any_of(kVipExact, [name](std::string_view exact) { return name == exact; })) {
        return true;
    }
    // Exclude headers/docs from kernel/driver VIP matches so `linux-headers` doesn't duplicate `linux`.
    if (name.ends_with("-headers") || name.ends_with("-docs")) {
        return false;
    }
    return std::ranges::any_of(kVipPrefixes, [name](std::string_view prefix) {
        return name.starts_with(prefix);
    });
}

std::string detectPackageGroup(std::string_view name) {
    for (const auto &rule : kGroupRules) {
        if (name.starts_with(rule.prefix)) {
            return std::string(rule.label);
        }
    }
    return {};
}

std::vector<PendingPackage> parseArchUpdateLines(std::string_view output, PackageSource source) {
    std::vector<PendingPackage> out;
    std::size_t pos = 0;

    while (pos < output.size()) {
        std::size_t end = output.find('\n', pos);
        if (end == std::string_view::npos) {
            end = output.size();
        }
        const std::string_view line = trimWhitespace(output.substr(pos, end - pos));
        pos = end < output.size() ? end + 1 : output.size();

        if (line.empty()) {
            continue;
        }
        const std::size_t arrow = line.find(" -> ");
        if (arrow == std::string_view::npos) {
            continue;
        }
        const std::string_view left = trimWhitespace(line.substr(0, arrow));
        const std::string_view newVer = trimWhitespace(line.substr(arrow + 4));
        const std::size_t space = left.find(' ');
        if (space == std::string_view::npos || newVer.empty()) {
            continue;
        }
        const std::string_view name = trimWhitespace(left.substr(0, space));
        const std::string_view oldVer = trimWhitespace(left.substr(space + 1));
        if (name.empty() || oldVer.empty()) {
            continue;
        }

        PendingPackage pkg;
        pkg.name = std::string(name);
        pkg.oldVersion = std::string(oldVer);
        pkg.newVersion = std::string(newVer);
        pkg.source = source;
        pkg.isExplicit = (source == PackageSource::Aur);
        pkg.isVip = isVipPackage(name);
        pkg.groupName = detectPackageGroup(name);
        out.push_back(std::move(pkg));
    }

    return out;
}

std::string_view flatpakIdFromRef(std::string_view ref) noexcept {
    const std::size_t first = ref.find('/');
    if (first == std::string_view::npos) {
        return {};
    }
    const std::string_view rest = ref.substr(first + 1);
    return rest.substr(0, rest.find('/'));
}

std::vector<PendingPackage> parseFlatpakUpdateLines(std::string_view output) {
    std::vector<PendingPackage> out;
    std::unordered_set<std::string> seen;
    std::size_t pos = 0;

    while (pos < output.size()) {
        std::size_t end = output.find('\n', pos);
        if (end == std::string_view::npos) {
            end = output.size();
        }
        const std::string_view line = trimWhitespace(output.substr(pos, end - pos));
        pos = end < output.size() ? end + 1 : output.size();

        if (line.empty()) {
            continue;
        }

        // Columns: application \t version \t branch (version may be empty)
        const std::size_t tab1 = line.find('\t');
        const std::string_view appId = trimWhitespace(tab1 == std::string_view::npos ? line : line.substr(0, tab1));
        if (appId.empty()) {
            continue;
        }
        std::string_view version;
        std::string_view branch;
        if (tab1 != std::string_view::npos) {
            const std::size_t tab2 = line.find('\t', tab1 + 1);
            if (tab2 == std::string_view::npos) {
                version = trimWhitespace(line.substr(tab1 + 1));
            } else {
                version = trimWhitespace(line.substr(tab1 + 1, tab2 - tab1 - 1));
                branch = trimWhitespace(line.substr(tab2 + 1));
            }
        }

        const std::string key = std::string(appId) + "/" + std::string(branch);
        if (!seen.insert(key).second) {
            continue;
        }

        PendingPackage pkg;
        pkg.name = std::string(appId);
        pkg.newVersion = !version.empty() ? std::string(version) : std::string(branch);
        pkg.source = PackageSource::Flatpak;
        pkg.isExplicit = true;
        pkg.isDesktopApp = true;
        out.push_back(std::move(pkg));
    }

    return out;
}

void enrichPendingPackages(
    std::vector<PendingPackage> &packages,
    const std::unordered_set<std::string> &explicitPackages,
    const std::unordered_set<std::string> &desktopAppPackages
) {
    for (auto &pkg : packages) {
        if (pkg.source == PackageSource::Flatpak) {
            pkg.isExplicit = true;
            pkg.isDesktopApp = true;
            continue;
        }
        if (explicitPackages.contains(pkg.name)) {
            pkg.isExplicit = true;
        }
        if (desktopAppPackages.contains(pkg.name)) {
            pkg.isDesktopApp = true;
        }
        pkg.isVip = pkg.isVip || isVipPackage(pkg.name);
        if (pkg.groupName.empty()) {
            pkg.groupName = detectPackageGroup(pkg.name);
        }
    }
}

void attachSecurityAdvisories(
    std::vector<PendingPackage> &packages,
    const std::vector<SecurityAdvisory> &advisories
) {
    if (packages.empty() || advisories.empty()) {
        return;
    }

    std::unordered_map<std::string_view, std::vector<const SecurityAdvisory *>> byPackage;
    for (const auto &adv : advisories) {
        if (isNotAffectedStatus(adv.status) || adv.fixedVersion.empty()) {
            continue;
        }
        for (const auto &pkgName : adv.packages) {
            byPackage[pkgName].push_back(&adv);
        }
    }

    for (auto &pkg : packages) {
        if (pkg.source == PackageSource::Flatpak || pkg.oldVersion.empty() || pkg.newVersion.empty()) {
            continue;
        }
        const auto it = byPackage.find(pkg.name);
        if (it == byPackage.end()) {
            continue;
        }

        std::unordered_set<std::string> seenCves(pkg.cveIds.begin(), pkg.cveIds.end());
        for (const SecurityAdvisory *adv : it->second) {
            if (compareArchVersions(pkg.oldVersion, adv->fixedVersion) < 0
                && compareArchVersions(pkg.newVersion, adv->fixedVersion) >= 0) {
                if (adv->severity > pkg.cveSeverity) {
                    pkg.cveSeverity = adv->severity;
                }
                for (const auto &cve : adv->cveIds) {
                    if (seenCves.insert(cve).second) {
                        pkg.cveIds.push_back(cve);
                    }
                }
                // Even if an advisory lists no individual CVE IDs, record the AVG name.
                if (adv->cveIds.empty() && !adv->name.empty() && seenCves.insert(adv->name).second) {
                    pkg.cveIds.push_back(adv->name);
                }
            }
        }
    }
}

FilterResult filterAndRankUpdates(
    std::vector<PendingPackage> packages,
    const std::vector<SecurityAdvisory> &advisories
) {
    attachSecurityAdvisories(packages, advisories);

    FilterResult result;
    result.totalPending = static_cast<int>(packages.size());

    std::unordered_set<std::string> countedCriticalCves;
    std::unordered_set<std::string> countedHighCves;
    std::unordered_set<std::string> countedAllCves;

    std::vector<PendingPackage> candidates;
    candidates.reserve(packages.size());

    for (auto &pkg : packages) {
        switch (pkg.source) {
        case PackageSource::Pacman:
            ++result.pacmanCount;
            break;
        case PackageSource::Aur:
            ++result.aurCount;
            break;
        case PackageSource::Flatpak:
            ++result.flatpakCount;
            break;
        }

        const bool hasCve = !pkg.cveIds.empty() || pkg.cveSeverity != Severity::None;
        if (hasCve) {
            for (const auto &cve : pkg.cveIds) {
                countedAllCves.insert(cve);
                if (pkg.cveSeverity == Severity::Critical) {
                    countedCriticalCves.insert(cve);
                } else if (pkg.cveSeverity == Severity::High) {
                    countedHighCves.insert(cve);
                }
            }
            if (pkg.cveIds.empty()) {
                const std::string synthetic = "advisory:" + pkg.name;
                countedAllCves.insert(synthetic);
                if (pkg.cveSeverity == Severity::Critical) {
                    countedCriticalCves.insert(synthetic);
                } else if (pkg.cveSeverity == Severity::High) {
                    countedHighCves.insert(synthetic);
                }
            }
        }

        const bool upstreamBump = (pkg.source == PackageSource::Flatpak)
            || isUpstreamVersionBump(pkg.oldVersion, pkg.newVersion);

        // Keep:
        // 1) Any package with a matched CVE (even libraries or pkgrel-only patches!)
        // 2) Any Flatpak app or AUR package
        // 3) Any VIP system package with an upstream bump
        // 4) Any desktop app or explicitly installed non-library package with an upstream bump
        const bool keep = hasCve
            || pkg.source == PackageSource::Flatpak
            || pkg.source == PackageSource::Aur
            || (pkg.isVip && upstreamBump)
            || ((pkg.isDesktopApp || (pkg.isExplicit && !isLibraryPrefix(pkg.name))) && upstreamBump)
            || (pkg.groupName == "KDE Plasma" && upstreamBump);

        if (keep) {
            candidates.push_back(std::move(pkg));
        } else {
            ++result.hiddenLibraryCount;
        }
    }

    result.criticalCveCount = static_cast<int>(countedCriticalCves.size());
    result.highCveCount = static_cast<int>(countedHighCves.size());
    result.totalCveCount = static_cast<int>(countedAllCves.size());

    // Group non-CVE pacman packages that belong to a collapsible family (>= 3 pending).
    std::map<std::string, std::vector<PendingPackage>> grouped;
    std::vector<PendingPackage> ungrouped;
    for (auto &pkg : candidates) {
        const bool hasCve = !pkg.cveIds.empty() || pkg.cveSeverity != Severity::None;
        if (!hasCve && pkg.source == PackageSource::Pacman && !pkg.groupName.empty()) {
            grouped[pkg.groupName].push_back(std::move(pkg));
        } else {
            ungrouped.push_back(std::move(pkg));
        }
    }

    for (auto &[groupLabel, members] : grouped) {
        if (members.size() >= 3) {
            UpdateEntry entry;
            entry.title = groupLabel;
            entry.oldVersion = members.front().oldVersion;
            entry.newVersion = members.front().newVersion;
            entry.source = PackageSource::Pacman;
            entry.collapsedCount = static_cast<int>(members.size());
            entry.memberPackages.reserve(members.size());
            for (const auto &member : members) {
                entry.memberPackages.push_back(member.name);
            }
            entry.isUpstreamBump = true;
            entry.isVip = std::ranges::any_of(members, [](const PendingPackage &p) { return p.isVip; });
            result.notableEntries.push_back(std::move(entry));
        } else {
            for (auto &member : members) {
                ungrouped.push_back(std::move(member));
            }
        }
    }

    for (auto &pkg : ungrouped) {
        UpdateEntry entry;
        entry.memberPackages.push_back(pkg.name);
        entry.title = std::move(pkg.name);
        entry.oldVersion = std::move(pkg.oldVersion);
        entry.newVersion = std::move(pkg.newVersion);
        entry.source = pkg.source;
        entry.collapsedCount = 1;
        entry.cveSeverity = pkg.cveSeverity;
        entry.cveIds = std::move(pkg.cveIds);
        entry.isSecurityFix = !entry.cveIds.empty() || entry.cveSeverity != Severity::None;
        entry.isUpstreamBump = (entry.source == PackageSource::Flatpak)
            || isUpstreamVersionBump(entry.oldVersion, entry.newVersion);
        entry.isVip = pkg.isVip;
        result.notableEntries.push_back(std::move(entry));
    }

    std::ranges::sort(result.notableEntries, [](const UpdateEntry &a, const UpdateEntry &b) {
        if (a.cveSeverity != b.cveSeverity) {
            return a.cveSeverity > b.cveSeverity;
        }
        if (a.isSecurityFix != b.isSecurityFix) {
            return a.isSecurityFix > b.isSecurityFix;
        }
        if (a.isVip != b.isVip) {
            return a.isVip > b.isVip;
        }
        if (a.collapsedCount != b.collapsedCount) {
            return a.collapsedCount > b.collapsedCount;
        }
        if (a.source != b.source) {
            return static_cast<int>(a.source) < static_cast<int>(b.source);
        }
        return a.title < b.title;
    });

    return result;
}

} // namespace fluctus::updater::core
