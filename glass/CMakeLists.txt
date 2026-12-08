# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Fluctus Glass: thin KWin compositor effect adapter (GPL-3.0-or-later, see LICENSE in this directory)
# delegating all Liquid Glass rendering to the standalone Apache-2.0 Rust `liquidglass` engine.
# Built against KWin's private development headers: rebuild after every KWin upgrade.

# Why the effect is skipped, for `just install` and `just glass build` to show (CMake's own output
# scrolls by unread). Cleared once everything is found.
unset(FLUCTUS_GLASS_SKIP_REASON CACHE)
function(fluctus_skip_glass reason)
    unset(FLUCTUS_GLASS_KWIN_VERSION CACHE)
    set(FLUCTUS_GLASS_SKIP_REASON "${reason}" CACHE INTERNAL "Why Fluctus Glass is not built")
endfunction()

find_package(KWin 6.8 CONFIG)
if(NOT KWin_FOUND)
    if(KWin_DIR AND NOT Vulkan_FOUND)
        # Since 6.8.4, KWin's headers include <vulkan/vulkan_core.h>, and KWinConfig.cmake needs
        # Vulkan; distro kwin packages do not pull in the headers.
        fluctus_skip_glass("KWin's headers need the Vulkan headers (vulkan/vulkan_core.h), which are not installed.")
        message(WARNING "Fluctus Glass: ${FLUCTUS_GLASS_SKIP_REASON} Skipping the KWin effect; "
            "`just doctor` names the package to install.")
    else()
        fluctus_skip_glass("KWin's development files were not found.")
        message(STATUS "Fluctus Glass: KWin development files not found; skipping the KWin effect.")
    endif()
    return()
endif()

# Effects only load into the exact KWin version they were built against. Reconfigure when KWin is
# upgraded, so a header change (like 6.8.4 starting to need Vulkan) is caught here and reported,
# not as a compile error deep in KWin's headers.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KWin_CONFIG}")

if(NOT ECM_FOUND)
    fluctus_skip_glass("extra-cmake-modules was not found.")
    message(STATUS "Fluctus Glass: needs extra-cmake-modules; skipping the KWin effect.")
    return()
endif()

fluctus_find_cargo("Fluctus Glass (crates/liquidglass)")

find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets)
find_package(KF6 6.0 REQUIRED COMPONENTS Config ConfigWidgets CoreAddons I18n KCMUtils WidgetsAddons)
find_package(KDecoration3 REQUIRED)
find_package(KWinDBusInterface CONFIG QUIET)

message(STATUS "Fluctus Glass: building against KWin ${KWin_VERSION}")
set(FLUCTUS_GLASS_KWIN_VERSION "${KWin_VERSION}" CACHE INTERNAL "KWin version Fluctus Glass is built against")

# Build the standalone Rust rendering engine as a minimal staticlib (gl + ffi only, zero wgpu bloat).
# It lands in the Cargo workspace's shared target/ directory, so every CMake preset, `cargo test`
# and CI reuse one compiled copy. Packagers can point FLUCTUS_CARGO_TARGET_DIR elsewhere.
set(FLUCTUS_CARGO_TARGET_DIR "${PROJECT_SOURCE_DIR}/target" CACHE PATH "Cargo target directory for Rust crates")
set(LG_CRATE_DIR "${PROJECT_SOURCE_DIR}/crates/liquidglass")
set(LG_RUST_LIB "${FLUCTUS_CARGO_TARGET_DIR}/release-ffi/libliquidglass.a")
set(LG_RUST_HEADER "${LG_CRATE_DIR}/include/liquidglass.h")

file(GLOB LG_RUST_SOURCES CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/Cargo.toml"
    "${PROJECT_SOURCE_DIR}/Cargo.lock"
    "${LG_CRATE_DIR}/Cargo.toml"
    "${LG_CRATE_DIR}/build.rs"
    "${LG_CRATE_DIR}/cbindgen.toml"
    "${LG_CRATE_DIR}/src/*.rs"
    "${LG_CRATE_DIR}/shaders/*.wgsl"
)

add_custom_command(
    OUTPUT "${LG_RUST_LIB}" "${LG_RUST_HEADER}"
    COMMAND "${CARGO_EXECUTABLE}" build
        --manifest-path "${LG_CRATE_DIR}/Cargo.toml"
        --profile release-ffi
        --locked
        --no-default-features
        --features "gl,ffi"
        --target-dir "${FLUCTUS_CARGO_TARGET_DIR}"
    DEPENDS ${LG_RUST_SOURCES}
    COMMENT "Building Rust liquidglass staticlib (gl,ffi) + liquidglass.h"
    VERBATIM
)

add_custom_target(fluctus_liquidglass_rust DEPENDS "${LG_RUST_LIB}" "${LG_RUST_HEADER}")

find_package(Threads REQUIRED)
add_library(Fluctus::LiquidGlassRust STATIC IMPORTED GLOBAL)
set_target_properties(Fluctus::LiquidGlassRust PROPERTIES
    IMPORTED_LOCATION "${LG_RUST_LIB}"
    INTERFACE_INCLUDE_DIRECTORIES "${LG_CRATE_DIR}/include"
    # What the Rust standard library inside the staticlib needs from the final link.
    INTERFACE_LINK_LIBRARIES "Threads::Threads;${CMAKE_DL_LIBS};m"
)
add_dependencies(Fluctus::LiquidGlassRust fluctus_liquidglass_rust)

# Pure helpers: no KWin dependency, unit-tested.
add_library(fluctus_glass_logic STATIC
    src/shapes.hpp
    src/shapes.cpp
    src/material.hpp
    src/material.cpp
    src/glassservice.hpp
    src/glassservice.cpp
)
set_target_properties(fluctus_glass_logic PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_include_directories(fluctus_glass_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(fluctus_glass_logic
    PUBLIC Qt6::Core Qt6::Gui Qt6::DBus Fluctus::GlassProtocol Fluctus::LiquidGlassRust
    PRIVATE fluctus_warnings
)

set(GLASS_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src")
configure_file(src/fluctusglass.qrc.in "${CMAKE_CURRENT_BINARY_DIR}/fluctusglass.qrc" @ONLY)

set(fluctusglass_SOURCES
    src/glasseffect.hpp
    src/glasseffect.cpp
    src/main.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/fluctusglass.qrc"
)
kconfig_add_kcfg_files(fluctusglass_SOURCES src/fluctusglassconfig.kcfgc)

add_library(fluctusglass MODULE ${fluctusglass_SOURCES})
set_target_properties(fluctusglass PROPERTIES AUTOMOC ON AUTORCC ON)
# The KWin factory macro expands to K_PLUGIN_FACTORY, which AUTOMOC cannot see through.
set_property(TARGET fluctusglass APPEND PROPERTY AUTOMOC_MACRO_NAMES KWIN_EFFECT_FACTORY_SUPPORTED_ENABLED)
target_include_directories(fluctusglass PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(fluctusglass PRIVATE
    fluctus_glass_logic
    Fluctus::LiquidGlassRust
    fluctus_warnings
    KWin::kwin
    KF6::ConfigGui
    KDecoration3::KDecoration
    ${CMAKE_DL_LIBS}
)
fluctus_allow_sanitizer_undefs(fluctusglass)
install(TARGETS fluctusglass DESTINATION ${KDE_INSTALL_PLUGINDIR}/kwin/effects/plugins)

add_subdirectory(kcm)

if(FLUCTUS_BUILD_TESTS)
    add_subdirectory(tests)
endif()
