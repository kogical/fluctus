# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus. Run `just` to see every recipe. The usual ones:
#
#   just install      build and install everything
#   just test         run every test
#   just dock update  rebuild and reinstall only the dock, then restart plasmashell
#
# Each component has its own justfile (scripts/just/); all of them share one
# CMake build tree and one Cargo target/ directory. Settings: see scripts/just/common.just.

import 'scripts/just/common.just'

# Fluctus Dock, the Plasma task manager applet
mod dock 'scripts/just/dock.just'
# Fluctus Battery, the adaptive Liquid Glass battery applet
mod battery 'scripts/just/battery.just'
# Fluctus Updater, weaponizing human compassion to keep your system up to date
mod updater 'scripts/just/updater.just'
# Fluctus Media, now playing from every media app
mod media 'scripts/just/media.just'
# Fluctus Glass, the KWin Liquid Glass effect
mod glass 'scripts/just/glass.just'
# liquidglass, the Rust rendering engine behind Fluctus Glass
mod liquidglass 'scripts/just/liquidglass.just'
# scintilla, the standalone async device discovery and battery crate
mod scintilla 'scripts/just/scintilla.just'

# List every recipe
[private]
default:
    @just --list --list-submodules

# Check the build tools and libraries, and say what to install and run next
doctor:
    @"{{ root }}/tools/doctor.sh" "{{ root }}" "{{ build_dir }}" "{{ state_dir }}"

# Build everything
build: (compile preset)

# Force CMake to configure again (after installing new libraries or changing options)
reconfigure:
    cd "{{ root }}" && cmake --preset "{{ preset }}" -DCMAKE_INSTALL_PREFIX="{{ prefix }}"

# Run every test: the Rust crates, then all C++ tests
test: liquidglass::test scintilla::test build (ctest preset)

# Run the C++ tests under AddressSanitizer + UndefinedBehaviorSanitizer
test-san: (compile san_preset) (ctest san_preset)

# Run clang-tidy and clippy
lint: build liquidglass::lint scintilla::lint
    # Qt adds this GCC-only flag to GCC builds; clang-tidy (always clang) rejects it.
    run-clang-tidy -quiet -removed-arg=-mno-direct-extern-access -p "{{ build_dir }}" '^{{ root }}/(extensions/(dock|battery|updater|media)/src|libs/glassclient|libs/mpris|extensions/glass/(src|kcm))/.*\.cpp$'

# Check docs/ against docs/WRITING.md: size limits, headers, links, index, stale docs
docs-check:
    python3 "{{ root }}/tools/docs-check.py" "{{ root }}"

# Everything CI checks
ci: test test-san lint

# Install every component that can be built here (asks for sudo when needed)
install: dock::install battery::install updater::install media::install
    #!/usr/bin/env bash
    if grep -q '^FLUCTUS_GLASS_KWIN_VERSION:' "{{ build_dir }}/CMakeCache.txt"; then
        just glass install
    else
        "{{ root }}/tools/glass-skipped.sh" "{{ build_dir }}/CMakeCache.txt" "{{ state_dir }}"
    fi

# Remove every installed component
uninstall: dock::uninstall battery::uninstall updater::uninstall media::uninstall glass::uninstall

# Reinstall everything, restart the glass effect and plasmashell (restart=ask|yes|no). New glass code
# runs only after logging out and back in: KWin keeps the plugin code it loaded at login.
update restart="ask": (validate-restart restart) dock::install battery::install updater::install media::install && (dock::finish-update restart)
    #!/usr/bin/env bash
    set -euo pipefail
    if grep -q '^FLUCTUS_GLASS_KWIN_VERSION:' "{{ build_dir }}/CMakeCache.txt"; then
        just glass update
    else
        "{{ root }}/tools/glass-skipped.sh" "{{ build_dir }}/CMakeCache.txt" "{{ state_dir }}"
    fi

# Render the brand kit's app icons (64 to 512 px) and social preview to PNG in build/branding/
branding:
    #!/usr/bin/env bash
    set -euo pipefail
    src="{{ root }}/assets/branding"
    out="{{ root }}/build/branding"
    mkdir -p "$out"
    render() { # svg, png, width, height
        if command -v rsvg-convert >/dev/null; then rsvg-convert -w "$3" -h "$4" "$1" -o "$2"
        elif command -v resvg >/dev/null; then resvg -w "$3" -h "$4" "$1" "$2"
        elif command -v magick >/dev/null; then magick -background none -density 384 "$1" -resize "${3}x${4}" "$2"
        else echo "Install rsvg-convert (librsvg), resvg or ImageMagick to render PNGs." >&2; exit 1
        fi
        echo "Wrote ${2#{{ root }}/}"
    }
    for shape in square rounded squircle; do
        for size in 64 128 256 512; do
            render "$src/logos/fluctus-app-icon-$shape.svg" "$out/fluctus-app-icon-$shape-$size.png" "$size" "$size"
        done
    done
    render "$src/social/fluctus-social-preview.svg" "$out/fluctus-social-preview-1280x640.png" 1280 640

# Delete build output: the CMake trees in build/ and Cargo's target/ (install records are kept)
clean:
    rm -rf "{{ root }}/build" "{{ root }}/target"
