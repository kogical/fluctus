# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Shared by every justfile. Recipes only name a script: the work happens in TypeScript under
# scripts/ts/src, run with Bun (see docs/dev/scripts.md).
#
# Settings come from the environment and are read by the scripts:
#   FLUCTUS_PREFIX   install prefix                     (default /usr)
#   FLUCTUS_PRESET   CMake preset in CMakePresets.json  (default release)

root := clean(source_directory() / "../..")
bun := require("bun")
ts := root / "scripts/ts/src"
