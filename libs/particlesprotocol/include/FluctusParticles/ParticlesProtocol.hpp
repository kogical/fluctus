// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Wire contract between Fluctus Particles (the KWin effect) and Apache-2.0 clients (such as the
// companion Plasma applet that publishes live desktop plasmoid colliders and triggers the
// click-to-ignore picker). Header-only and dependency-free apart from QtCore.
//
// Service   com.kogical.Fluctus.Particles         (owned by KWin while the effect is loaded)
// Object    /com/kogical/Fluctus/Particles
// Interface com.kogical.Fluctus.Particles1
//
//   GetState() -> a{sv}
//   SetConfig(a{sv} params)
//   SetPlasmoidColliders(av colliders)            each item: { key, label, x, y, width, height, radius, hasBackground, glass }
//   StartIgnorePicker()
//   CancelIgnorePicker()
//   AddIgnored(s key, s label)
//   RemoveIgnored(s key)
//   ClearIgnored()
//   ClearSnow()
//   signal StateChanged(a{sv} state)
//   signal PickModeChanged(b active)
//   signal ElementIgnored(s key, s label, b ignored)
#pragma once

#include <QLatin1StringView>

#include <cstdint>
#include <string_view>

namespace fluctus::particles::protocol {

inline constexpr unsigned int kVersion = 1;

inline constexpr QLatin1StringView kService{"com.kogical.Fluctus.Particles"};
inline constexpr QLatin1StringView kPath{"/com/kogical/Fluctus/Particles"};
inline constexpr QLatin1StringView kInterface{"com.kogical.Fluctus.Particles1"};

/// KWin plugin id of the effect (`org.kde.kwin.Effects.isEffectLoaded` / `loadEffect`).
inline constexpr QLatin1StringView kEffectId{"fluctusparticles"};

/// Upper bound on plasmoid colliders accepted in one D-Bus update.
inline constexpr int kMaxPlasmoidColliders = 256;

namespace key {
inline constexpr QLatin1StringView kEnabled{"enabled"};
inline constexpr QLatin1StringView kPreset{"preset"};
inline constexpr QLatin1StringView kIntensity{"intensity"};
inline constexpr QLatin1StringView kWind{"wind"};
inline constexpr QLatin1StringView kMaxSnowHeight{"maxSnowHeight"};
inline constexpr QLatin1StringView kAccumulationRate{"accumulationRate"};
inline constexpr QLatin1StringView kOpacity{"opacity"};
inline constexpr QLatin1StringView kSpawnTopFraction{"spawnTopFraction"};
inline constexpr QLatin1StringView kMinFlakeSize{"minFlakeSize"};
inline constexpr QLatin1StringView kMaxFlakeSize{"maxFlakeSize"};
inline constexpr QLatin1StringView kFallSpeed{"fallSpeed"};
inline constexpr QLatin1StringView kTurbulence{"turbulence"};
inline constexpr QLatin1StringView kCursorRadius{"cursorRadius"};
inline constexpr QLatin1StringView kMeltSpeed{"meltSpeed"};
inline constexpr QLatin1StringView kAccumulateWindows{"accumulateWindows"};
inline constexpr QLatin1StringView kAccumulatePanels{"accumulatePanels"};
inline constexpr QLatin1StringView kAccumulatePlasmoids{"accumulatePlasmoids"};
inline constexpr QLatin1StringView kAccumulateScreenBottom{"accumulateScreenBottom"};
inline constexpr QLatin1StringView kScreenBottomInFront{"screenBottomInFront"};
inline constexpr QLatin1StringView kSlideOffWidgets{"slideOffWidgets"};
inline constexpr QLatin1StringView kCursorInteraction{"cursorInteraction"};
inline constexpr QLatin1StringView kBackgroundLayer{"backgroundLayer"};
inline constexpr QLatin1StringView kForegroundLayer{"foregroundLayer"};
inline constexpr QLatin1StringView kPickMode{"pickMode"};
inline constexpr QLatin1StringView kIgnoredKeys{"ignoredKeys"};
inline constexpr QLatin1StringView kIgnoredLabels{"ignoredLabels"};
inline constexpr QLatin1StringView kPlasmoidCount{"plasmoidCount"};
} // namespace key

namespace collider {
inline constexpr QLatin1StringView kKey{"key"};
inline constexpr QLatin1StringView kLabel{"label"};
inline constexpr QLatin1StringView kX{"x"};
inline constexpr QLatin1StringView kY{"y"};
inline constexpr QLatin1StringView kWidth{"width"};
inline constexpr QLatin1StringView kHeight{"height"};
inline constexpr QLatin1StringView kRadius{"radius"};
inline constexpr QLatin1StringView kHasBackground{"hasBackground"};
inline constexpr QLatin1StringView kGlass{"glass"};
} // namespace collider

/// Deterministic 64-bit FNV-1a hash mapping string collider keys (window UUIDs, plasmoid IDs,
/// screen names) to stable numeric IDs for the Rust engine. Never returns 0.
[[nodiscard]] constexpr std::uint64_t stableColliderId(std::string_view text) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const char ch : text) {
        hash ^= static_cast<unsigned char>(ch);
        hash *= 1099511628211ULL;
    }
    return hash == 0 ? 1ULL : hash;
}

} // namespace fluctus::particles::protocol
