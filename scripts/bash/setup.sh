#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Check (or with --install, install) only the bootstrap tools needed to launch
# the Fluctus wizard: git, just, and Bun. The wizard checks and installs the
# remaining C++/Rust/KDE build dependencies.
#
# Usage: scripts/bash/setup.sh [--install]
#   --install  install missing bootstrap tools, then launch `just wizard`
#              (or instruct you to restart your shell first if Bun's PATH needs it).
#
# Exits 1 when something is still missing (without --install).
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
install=false
case "${1:-}" in
    --install) install=true ;;
    "") ;;
    -h | --help) sed -n '5,13p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "usage: scripts/bash/setup.sh [--install]" >&2; exit 2 ;;
esac

pinned_bun="$(sed -n 's/.*"packageManager": *"bun@\([^"]*\)".*/\1/p' "$root/scripts/ts/package.json")"

if command -v pacman >/dev/null; then pm=pacman
elif command -v apt-get >/dev/null; then pm=apt
elif command -v dnf >/dev/null; then pm=dnf
else pm=""
fi

tools=(
    "git|fetching updates|git|git|git"
    "just|running repository recipes|just|just|just"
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
    printf '  missing  bun (running the wizard and repository scripts)\n'
fi

if [ ${#missing[@]} -eq 0 ] && $bun_ok; then
    if $install; then
        cd "$root"
        exec just wizard
    fi
    echo
    echo "All set. Next: just wizard"
    exit 0
fi

if ! $install; then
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
fi

install_with_pm() {
    case "$pm" in
        pacman) sudo pacman -S --needed "$@" ;;
        apt) sudo apt-get update && sudo apt-get install -y "$@" ;;
        dnf) sudo dnf install -y "$@" ;;
        *) echo "error: no supported package manager found (pacman, apt, dnf)" >&2; exit 1 ;;
    esac
}

if [ ${#packages[@]} -gt 0 ]; then
    install_with_pm "${packages[@]}"
fi

shell_restart_needed=false
if ! $bun_ok; then
    if command -v bun >/dev/null; then
        bun upgrade
    else
        if ! command -v unzip >/dev/null; then
            install_with_pm unzip
        fi
        curl -fsSL https://bun.sh/install | bash
        if [[ ":${PATH}:" != *":${HOME}/.bun/bin:"* ]]; then
            shell_restart_needed=true
        fi
    fi
fi

if $shell_restart_needed || ! command -v bun >/dev/null || ! command -v just >/dev/null; then
    echo
    echo "Bootstrap tools installed. Restart your shell so PATH updates take effect, then run:"
    echo "  just wizard"
    exit 0
fi

cd "$root"
exec just wizard
