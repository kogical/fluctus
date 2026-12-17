# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Kogical.LiquidGlass — reusable Qt Quick glass material (QML + one fragment shader).
#
# Use from any Qt 6.8+ CMake project:
#     add_subdirectory(path/to/liquidglass)
#     target_link_libraries(myapp PRIVATE kogical_liquidglass)
# then in QML:
#     import Kogical.LiquidGlass
#
# Builds a STATIC QML module without a plugin: its qmldir, QML and compiled shader land in
# the qrc:/qt/qml/Kogical/LiquidGlass resource path, which Qt's QML engine searches by default.
cmake_minimum_required(VERSION 3.21)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick ShaderTools)

# Enable PIC directory-wide before qt_add_qml_module/qt_add_shaders: Qt creates internal
# *_resources_* OBJECT libraries that inherit CMAKE_POSITION_INDEPENDENT_CODE rather than the
# parent target's POSITION_INDEPENDENT_CODE property, so per-target PIC fails to link into shared
# plugins on toolchains without default-PIE.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

qt_add_library(kogical_liquidglass STATIC)

set_source_files_properties(GlassMaterials.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(kogical_liquidglass
    URI Kogical.LiquidGlass
    VERSION 1.0
    NO_PLUGIN
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/qml/Kogical/LiquidGlass"
    QML_FILES
        LiquidGlass.qml
        GlassMaterials.qml
)

# qsb has no #include support: inline the shading core into the Qt Quick shader before baking it.
# liquidglass_core.glsl is generated from crates/liquidglass/shaders/optics.wgsl and committed, so
# this module builds without Rust; `cargo test` in crates/liquidglass fails while it is stale.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/liquidglass_core.glsl" _lg_core)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/liquidglass.frag" _lg_frag)
string(REPLACE "#include \"liquidglass_core.glsl\"" "${_lg_core}" _lg_frag "${_lg_frag}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/shaders/liquidglass.frag" CONTENT "${_lg_frag}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    shaders/liquidglass_core.glsl
    shaders/liquidglass.frag
)

qt_add_shaders(kogical_liquidglass "kogical_liquidglass_shaders"
    PREFIX "/qt/qml/Kogical/LiquidGlass"
    BASE "${CMAKE_CURRENT_BINARY_DIR}"
    FILES
        "${CMAKE_CURRENT_BINARY_DIR}/shaders/liquidglass.frag"
)

# Qt Quick's ShaderEffect binds the stage input, sampler and uniforms by name: check that the baked
# shader still exposes the names LiquidGlass.qml and Qt's vertex shader rely on.
if(FLUCTUS_BUILD_TESTS AND TARGET Qt6::qsb)
    add_test(
        NAME LiquidGlassQsbReflection
        COMMAND "${CMAKE_COMMAND}"
            "-DQSB=$<TARGET_FILE:Qt6::qsb>"
            "-DQSB_FILE=${CMAKE_CURRENT_BINARY_DIR}/.qsb/shaders/liquidglass.frag.qsb"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/verify_qsb_reflection.cmake"
    )
    set_tests_properties(LiquidGlassQsbReflection PROPERTIES LABELS "liquidglass")
endif()

target_link_libraries(kogical_liquidglass PUBLIC Qt6::Quick)

# Consumers compile against the AUTOGEN include dir Qt exports, which AUTOGEN only creates when
# it runs: create it now so they build cleanly with -Wmissing-include-dirs.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/kogical_liquidglass_autogen/include")

# Qt's internal *_resources_* object libraries inherit that include dir too, but do not wait for
# AUTOGEN, so after a clean they compile before it exists. Qt creates some of them when it
# finalizes the module at the end of this directory, hence the deferred call.
function(_kogical_liquidglass_order_resources)
    get_directory_property(_targets BUILDSYSTEM_TARGETS)
    foreach(_target IN LISTS _targets)
        if(_target MATCHES "^kogical_liquidglass_resources_[0-9]+$")
            add_dependencies(${_target} kogical_liquidglass_autogen)
        endif()
    endforeach()
endfunction()
cmake_language(DEFER CALL _kogical_liquidglass_order_resources)
