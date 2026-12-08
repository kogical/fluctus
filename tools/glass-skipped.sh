#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Explain why Fluctus Glass was not built, from the reason glass/CMakeLists.txt recorded in the
# CMake cache, and warn when an older build is still installed: KWin refuses to load an effect
# built for another KWin version, so after a KWin upgrade the glass silently disappears.
#
# Usage: glass-skipped.sh <CMakeCache.txt> <state dir>

cache="$1"
state_dir="$2"

reason="$(sed -n 's/^FLUCTUS_GLASS_SKIP_REASON:INTERNAL=//p' "$cache" 2>/dev/null)"
[ -n "$reason" ] || reason="CMake did not find what it needs."

if [ -t 2 ]; then b=$'\e[1;33m'; r=$'\e[0m'; else b=; r=; fi
printf '%sSkipped Fluctus Glass:%s %s\n' "$b" "$r" "$reason" >&2
if [ -f "$state_dir/glass.manifest" ]; then
    printf '  Your installed Fluctus Glass was built for an older KWin and will not load until it is rebuilt.\n' >&2
fi
printf "  Run 'just doctor' to see what to install, then 'just reconfigure' and install again.\n" >&2
