// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later

#include "particleseffect.hpp"

namespace KWin {

KWIN_EFFECT_FACTORY_SUPPORTED_ENABLED(fluctus::particles::ParticlesEffect,
    "metadata.json",
    return fluctus::particles::ParticlesEffect::supported();,
    return fluctus::particles::ParticlesEffect::enabledByDefault();)

} // namespace KWin

#include "main.moc"
