# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Particles:
#   effect/   thin KWin 6.8 compositor effect stub + Desktop Effects KCM (GPL-3.0-or-later)
#             delegating all simulation, accumulation & GPU rendering to crates/particles (Apache-2.0)
#   tests/    headless unit tests for the D-Bus service, Plasma config parser, ignore list & Rust FFI

add_subdirectory(effect)

if(FLUCTUS_BUILD_TESTS AND TARGET fluctus_particles_logic)
    add_subdirectory(tests)
endif()
