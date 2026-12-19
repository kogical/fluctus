// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string_view>

namespace fluctus::updater::core {

struct SplitArchVersion {
    std::string_view epoch;
    std::string_view version;
    std::string_view release;
};

/// Splits an Arch EVR string (`[epoch:]version[-pkgrel]`) into its components.
[[nodiscard]] SplitArchVersion splitArchVersion(std::string_view evr) noexcept;

/// Compares two Arch package versions using ALPM `vercmp` semantics.
/// Returns < 0 if a < b, 0 if equal, > 0 if a > b.
[[nodiscard]] int compareArchVersions(std::string_view a, std::string_view b) noexcept;

/// True when the upstream version (epoch or pkgver) changed rather than only pkgrel.
[[nodiscard]] bool isUpstreamVersionBump(std::string_view oldVer, std::string_view newVer) noexcept;

} // namespace fluctus::updater::core
