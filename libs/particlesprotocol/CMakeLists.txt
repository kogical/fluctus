# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Header-only D-Bus protocol shared between the GPL Fluctus Particles KWin effect and Apache-2.0
# clients (such as the Fluctus Particles Plasma applet). Depends only on QtCore; never links GPL.

add_library(fluctus_particlesprotocol INTERFACE)
add_library(Fluctus::ParticlesProtocol ALIAS fluctus_particlesprotocol)
target_include_directories(fluctus_particlesprotocol INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
