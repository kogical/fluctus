# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Fluctus Particles: thin KWin compositor effect stub (GPL-3.0-or-later) delegating all particle
# simulation, occlusion math, accumulation heightfields and zero-copy GPU rendering to the
# Apache-2.0 Rust `particles` crate.

unset(FLUCTUS_PARTICLES_SKIP_REASON CACHE)
function(fluctus_skip_particles reason)
    unset(FLUCTUS_PARTICLES_KWIN_VERSION CACHE)
    set(FLUCTUS_PARTICLES_SKIP_REASON "${reason}" CACHE INTERNAL "Why Fluctus Particles effect is not built")
endfunction()

find_package(KWin 6.8 CONFIG)
if(NOT KWin_FOUND)
    if(KWin_DIR AND NOT Vulkan_FOUND)
        fluctus_skip_particles("KWin's headers need the Vulkan headers (vulkan/vulkan_core.h), which are not installed.")
        message(WARNING "Fluctus Particles: ${FLUCTUS_PARTICLES_SKIP_REASON} Skipping the KWin effect.")
    else()
        fluctus_skip_particles("KWin's development files were not found.")
        message(STATUS "Fluctus Particles: KWin development files not found; skipping the KWin effect.")
    endif()
    return()
endif()

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KWin_CONFIG}")

if(NOT ECM_FOUND)
    fluctus_skip_particles("extra-cmake-modules was not found.")
    message(STATUS "Fluctus Particles: needs extra-cmake-modules; skipping the KWin effect.")
    return()
endif()

fluctus_find_cargo("Fluctus Particles (crates/particles)")

find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets)
find_package(KF6 6.0 REQUIRED COMPONENTS Config ConfigWidgets CoreAddons I18n KCMUtils WidgetsAddons)

message(STATUS "Fluctus Particles: building KWin effect against KWin ${KWin_VERSION}")
set(FLUCTUS_PARTICLES_KWIN_VERSION "${KWin_VERSION}" CACHE INTERNAL "KWin version Fluctus Particles is built against")

set(FLUCTUS_CARGO_TARGET_DIR "${PROJECT_SOURCE_DIR}/target" CACHE PATH "Cargo target directory for Rust crates")
set(PARTICLES_CRATE_DIR "${PROJECT_SOURCE_DIR}/crates/particles")
set(PARTICLES_RUST_LIB "${FLUCTUS_CARGO_TARGET_DIR}/release-ffi/libparticles.a")

file(GLOB PARTICLES_RUST_SOURCES CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/Cargo.toml"
    "${PROJECT_SOURCE_DIR}/Cargo.lock"
    "${PARTICLES_CRATE_DIR}/Cargo.toml"
    "${PARTICLES_CRATE_DIR}/build.rs"
    "${PARTICLES_CRATE_DIR}/cbindgen.toml"
    "${PARTICLES_CRATE_DIR}/src/*.rs"
    "${PARTICLES_CRATE_DIR}/shaders/*.wgsl"
)

add_custom_command(
    OUTPUT "${PARTICLES_RUST_LIB}"
    COMMAND "${CARGO_EXECUTABLE}" build
        --manifest-path "${PARTICLES_CRATE_DIR}/Cargo.toml"
        --profile release-ffi
        --locked
        --no-default-features
        --features "gl,ffi"
        --target-dir "${FLUCTUS_CARGO_TARGET_DIR}"
    DEPENDS ${PARTICLES_RUST_SOURCES}
    COMMENT "Building Rust particles staticlib (gl,ffi)"
    VERBATIM
)

add_custom_target(fluctus_particles_rust DEPENDS "${PARTICLES_RUST_LIB}")

find_package(Threads REQUIRED)
add_library(Fluctus::ParticlesRust STATIC IMPORTED GLOBAL)
set_target_properties(Fluctus::ParticlesRust PROPERTIES
    IMPORTED_LOCATION "${PARTICLES_RUST_LIB}"
    INTERFACE_INCLUDE_DIRECTORIES "${PARTICLES_CRATE_DIR}/include"
    INTERFACE_LINK_LIBRARIES "Threads::Threads;${CMAKE_DL_LIBS};m"
)
add_dependencies(Fluctus::ParticlesRust fluctus_particles_rust)

# Pure Qt + Rust FFI service/config helpers: zero KWin dependency, unit-tested.
add_library(fluctus_particles_logic STATIC
    src/particlesservice.hpp
    src/particlesservice.cpp
)
set_target_properties(fluctus_particles_logic PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_include_directories(fluctus_particles_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(fluctus_particles_logic
    PUBLIC Qt6::Core Qt6::Gui Qt6::DBus Fluctus::ParticlesProtocol Fluctus::ParticlesRust
    PRIVATE fluctus_warnings
)

set(fluctusparticles_SOURCES
    src/particleseffect.hpp
    src/particleseffect.cpp
    src/main.cpp
)
kconfig_add_kcfg_files(fluctusparticles_SOURCES src/fluctusparticlesconfig.kcfgc)

add_library(fluctusparticles MODULE ${fluctusparticles_SOURCES})
set_target_properties(fluctusparticles PROPERTIES AUTOMOC ON)
set_property(TARGET fluctusparticles APPEND PROPERTY AUTOMOC_MACRO_NAMES KWIN_EFFECT_FACTORY_SUPPORTED_ENABLED)
target_include_directories(fluctusparticles PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(fluctusparticles PRIVATE
    fluctus_particles_logic
    Fluctus::ParticlesRust
    fluctus_warnings
    KWin::kwin
    KF6::ConfigGui
    ${CMAKE_DL_LIBS}
)
fluctus_allow_sanitizer_undefs(fluctusparticles)
install(TARGETS fluctusparticles DESTINATION ${KDE_INSTALL_PLUGINDIR}/kwin/effects/plugins)

add_subdirectory(kcm)
