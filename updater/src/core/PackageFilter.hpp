// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/UpdaterTypes.hpp"

#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace fluctus::updater::core {

/// True for kernels, drivers, desktop stack, and core security packages that should always stay
/// visible even if installed as a dependency.
[[nodiscard]] bool isVipPackage(std::string_view name) noexcept;

/// Returns a display group name (e.g. `"KDE Plasma"`, `"KDE Frameworks 6"`, `"Qt 6"`) for
/// families of packages that should collapse into a single summary entry when >= 3 bump together.
[[nodiscard]] std::string detectPackageGroup(std::string_view name);

/// Parses `checkupdates` or `paru -Qua` lines of the form `<name> <old> -> <new>`.
[[nodiscard]] std::vector<PendingPackage> parseArchUpdateLines(
    std::string_view output,
    PackageSource source
);

/// Parses `flatpak remote-ls --updates --app --columns=application,version,branch` lines.
[[nodiscard]] std::vector<PendingPackage> parseFlatpakUpdateLines(std::string_view output);

/// Returns the ID part of a Flatpak ref (`app/org.gimp.GIMP/x86_64/stable` -> `org.gimp.GIMP`),
/// or an empty view when the ref has no ID.
[[nodiscard]] std::string_view flatpakIdFromRef(std::string_view ref) noexcept;

/// Enriches pending Arch packages with explicit/desktop/CLI/VIP flags and detected groups.
void enrichPendingPackages(
    std::vector<PendingPackage> &packages,
    const std::unordered_set<std::string> &explicitPackages,
    const std::unordered_set<std::string> &desktopAppPackages
);

/// Matches all pending packages (including libraries!) against Arch Security Tracker advisories.
/// An advisory matches when `status != "Not affected"`, `fixedVersion` is non-empty,
/// `oldVersion < fixedVersion`, and `newVersion >= fixedVersion`.
void attachSecurityAdvisories(
    std::vector<PendingPackage> &packages,
    const std::vector<SecurityAdvisory> &advisories
);

/// Filters out library noise, promotes any library with a matched CVE, collapses package families
/// (e.g. `plasma-*`, `kf6-*`, `qt6-*`), and sorts notable entries by security severity -> VIP ->
/// upstream app bumps -> source -> title.
[[nodiscard]] FilterResult filterAndRankUpdates(
    std::vector<PendingPackage> packages,
    const std::vector<SecurityAdvisory> &advisories
);

} // namespace fluctus::updater::core
