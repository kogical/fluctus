# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Shared build settings for every Fluctus component: language level, build speed-ups and the
# strict warning / sanitizer flags required by docs/dev/coding-standards.md. Included once from the top-level
# CMakeLists.txt so all components compile identically.

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(FLUCTUS_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}")

option(FLUCTUS_ENABLE_SANITIZERS "Enable ASan + UBSan for Fluctus targets" OFF)
option(FLUCTUS_USE_PCH "Use precompiled headers to speed up C++ builds" ON)
option(FLUCTUS_USE_FAST_LINKER "Prefer mold or lld when available" ON)

# Auto-detect a compiler cache (sccache / ccache) when not explicitly configured.
if(NOT CMAKE_CXX_COMPILER_LAUNCHER)
    find_program(FLUCTUS_CCACHE_PROGRAM NAMES sccache ccache)
    if(FLUCTUS_CCACHE_PROGRAM)
        set(CMAKE_CXX_COMPILER_LAUNCHER "${FLUCTUS_CCACHE_PROGRAM}")
        message(STATUS "Using compiler launcher: ${FLUCTUS_CCACHE_PROGRAM}")
    endif()
endif()

# Prefer a fast linker (mold or lld) when available.
if(FLUCTUS_USE_FAST_LINKER AND NOT CMAKE_LINKER_TYPE)
    find_program(FLUCTUS_MOLD_LINKER mold)
    find_program(FLUCTUS_LLD_LINKER lld)
    if(FLUCTUS_MOLD_LINKER)
        set(CMAKE_LINKER_TYPE MOLD)
        message(STATUS "Using fast linker: mold")
    elseif(FLUCTUS_LLD_LINKER)
        set(CMAKE_LINKER_TYPE LLD)
        message(STATUS "Using fast linker: lld")
    endif()
endif()

# Strict warning flags, applied only to Fluctus targets (never to third-party headers).
if(NOT TARGET fluctus_warnings)
    add_library(fluctus_warnings INTERFACE)
    add_library(Fluctus::Warnings ALIAS fluctus_warnings)
    target_compile_options(fluctus_warnings INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
        -Wnon-virtual-dtor
    )
    if(FLUCTUS_ENABLE_SANITIZERS)
        target_compile_options(fluctus_warnings INTERFACE
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
        )
        target_link_options(fluctus_warnings INTERFACE
            -fsanitize=address,undefined
        )
    endif()
endif()

# Loadable plugins (Plasma applets, KWin effects): Clang does not link the ASan/UBSan runtime
# into shared objects (the host executable provides it), so ECM's -Wl,--no-undefined would fail.
function(fluctus_allow_sanitizer_undefs target)
    if(FLUCTUS_ENABLE_SANITIZERS)
        target_link_options(${target} PRIVATE -Wl,-z,undefs)
    endif()
endfunction()

# find_program() caches the path it finds, and the cache outlives the toolchain: swapping the
# distro's rust package for rustup leaves a dead /usr/bin/cargo that every build then fails on.
# Search again when the cached file is gone, and reconfigure whenever that file changes or
# disappears, so a moved toolchain fixes itself on the next build.
function(fluctus_find_cargo purpose)
    if(CARGO_EXECUTABLE AND NOT EXISTS "${CARGO_EXECUTABLE}")
        unset(CARGO_EXECUTABLE CACHE)
    endif()
    find_program(CARGO_EXECUTABLE cargo)
    if(NOT CARGO_EXECUTABLE)
        message(FATAL_ERROR "${purpose} requires Cargo (Rust toolchain).")
    endif()
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CARGO_EXECUTABLE}")
endfunction()

# target_precompile_headers() that also rebuilds the precompiled header when the compiler changes.
# Neither CMake nor Ninja track the compiler binary, so after a GCC upgrade every file warns
# "created by a different GCC executable [-Winvalid-pch]" and compiles without the PCH. The PCH
# includes a generated header holding a hash of the compiler, rewritten only when the hash changes.
function(fluctus_precompile_headers target)
    set(stamp "${CMAKE_BINARY_DIR}/fluctus_compiler_stamp.h")
    if(NOT TARGET fluctus_compiler_stamp)
        # GCC's driver (c++) stays the same across upgrades; cc1plus is the compiler proper.
        set(compiler "${CMAKE_CXX_COMPILER}")
        if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            execute_process(
                COMMAND "${CMAKE_CXX_COMPILER}" -print-prog-name=cc1plus
                OUTPUT_VARIABLE cc1plus
                OUTPUT_STRIP_TRAILING_WHITESPACE
            )
            if(IS_ABSOLUTE "${cc1plus}" AND EXISTS "${cc1plus}")
                set(compiler "${cc1plus}")
            endif()
        endif()
        file(REAL_PATH "${compiler}" compiler)
        # The PCH needs the header to exist before the first build fills in the hash.
        if(NOT EXISTS "${stamp}")
            file(WRITE "${stamp}" "// Compiler stamp, written at build time.\n")
        endif()
        add_custom_target(fluctus_compiler_stamp
            BYPRODUCTS "${stamp}"
            COMMAND "${CMAKE_COMMAND}" -DCOMPILER=${compiler} -DSTAMP=${stamp}
                -P "${FLUCTUS_CMAKE_DIR}/FluctusCompilerStamp.cmake"
            VERBATIM
        )
    endif()
    target_precompile_headers(${target} PRIVATE ${ARGN} "${stamp}")
    add_dependencies(${target} fluctus_compiler_stamp)
endfunction()
