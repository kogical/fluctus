# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Run at build time (cmake -P) by fluctus_precompile_headers(): records a hash of the compiler
# binary in STAMP, touching the file only when the hash changes. Precompiled headers depend on
# the stamp, so a compiler upgrade rebuilds them instead of GCC ignoring them with
# -Winvalid-pch. A hash, not the file time: pacman keeps the package's build time on files.

file(SHA256 "${COMPILER}" hash)
if(EXISTS "${STAMP}")
    file(READ "${STAMP}" previous)
endif()
if(NOT "${previous}" STREQUAL "${hash}")
    file(WRITE "${STAMP}" "${hash}")
endif()
