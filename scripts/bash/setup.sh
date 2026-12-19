#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Check that a fresh machine has the tools Fluctus needs before anything else can run: git, a
# C++ compiler, CMake, Ninja, Rust, just and Bun. Everything after that, the Qt, KDE and KWin
# libraries included, is checked by `just doctor`.
#
# Usage: scripts/bash/setup.sh [--install]
#   --install  install what's missing with pacman, apt or dnf (asks for sudo). Bun is pinned in
#              scripts/ts/package.json, so it is left to its own installer; the script prints the
#              command.
#
# Exits 1 when something is still missing.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
install=false
case "${1:-}" in
    --install) install=true ;;
    "") ;;
    -h | --help) sed -n '5,14p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "usage: scripts/bash/setup.sh [--install]" >&2; exit 2 ;;
esac

pinned_bun="$(sed -n 's/.*"packageManager": *"bun@\([^"]*\)".*/\1/p' "$root/scripts/ts/package.json")"

if command -v pacman >/dev/null; then pm=pacman
elif command -v apt-get >/dev/null; then pm=apt
elif command -v dnf >/dev/null; then pm=dnf
else pm=""
fi

# tool, what it's for, then its package for pacman, apt and dnf.
tools=(
    "git|fetching updates|git|git|git"
    "c++|compiling the C++|base-devel|g++|gcc-c++"
    "cmake|configuring the build|cmake|cmake|cmake"
    "ninja|building|ninja|ninja-build|ninja-build"
    "cargo|building the Rust crates|rust|cargo|cargo"
    "just|running every recipe|just|just|just"
)

missing=()
packages=()
for entry in "${tools[@]}"; do
    IFS='|' read -r tool why pacman apt dnf <<<"$entry"
    if command -v "$tool" >/dev/null; then
        printf '  ok       %s\n' "$tool"
    else
        printf '  missing  %s (%s)\n' "$tool" "$why"
        missing+=("$tool")
        case "$pm" in
            pacman) packages+=("$pacman") ;;
            apt) packages+=("$apt") ;;
            dnf) packages+=("$dnf") ;;
        esac
    fi
done

bun_ok=false
if command -v bun >/dev/null; then
    version="$(bun --version)"
    # Older than the pin's major.minor counts as missing: the scripts need its APIs.
    if [ "$(printf '%s\n%s\n' "${pinned_bun%.*}" "${version%.*}" | sort -V | head -1)" = "${pinned_bun%.*}" ]; then
        printf '  ok       bun %s\n' "$version"
        bun_ok=true
    else
        printf '  old      bun %s (the scripts need %s or newer)\n' "$version" "$pinned_bun"
    fi
else
    printf '  missing  bun (running every script)\n'
fi
if $install && [ ${#packages[@]} -gt 0 ]; then
    case "$pm" in
        pacman) sudo pacman -S --needed "${packages[@]}" ;;
        apt) sudo apt-get install "${packages[@]}" ;;
        dnf) sudo dnf install "${packages[@]}" ;;
    esac
    exec "$0"
fi

if [ ${#missing[@]} -eq 0 ] && $bun_ok; then
    echo
    echo "All set. Next: just doctor"
    exit 0
fi

echo
if [ ${#packages[@]} -gt 0 ]; then
    echo "Run scripts/bash/setup.sh --install, or install: ${packages[*]}"
elif [ ${#missing[@]} -gt 0 ]; then
    echo "Install with your package manager: ${missing[*]}"
fi
if ! $bun_ok; then
    echo "Install Bun $pinned_bun: curl -fsSL https://bun.sh/install | bash -s \"bun-v$pinned_bun\""
fi
exit 1
