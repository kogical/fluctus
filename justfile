# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus. Run `just` to see every recipe. The usual ones:
#
#   just install      build and install everything
#   just test         run every test
#   just dock update  rebuild and reinstall only the dock, then restart plasmashell
#
# Each component has its own module in scripts/just/; every recipe runs a TypeScript script in
# scripts/ts/src with Bun. All components share one CMake build tree and one Cargo target/.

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
# The TypeScript scripts behind every recipe
mod scripts 'scripts/just/scripts.just'

# List every recipe
[private]
default:
    @just --list --list-submodules

# Check the build tools and libraries, and say what to install and run next
doctor:
    @{{ bun }} {{ ts }}/doctor/cli.ts

# Build everything
build:
    @{{ bun }} {{ ts }}/build/cli.ts build

# Force CMake to configure again (after installing new libraries or changing options)
reconfigure:
    @{{ bun }} {{ ts }}/build/cli.ts reconfigure

# Run every test: the Rust crates, then all C++ tests
test:
    @{{ bun }} {{ ts }}/build/cli.ts test

# Run the C++ tests under AddressSanitizer + UndefinedBehaviorSanitizer
test-san:
    @{{ bun }} {{ ts }}/build/cli.ts test-san

# Run clang-tidy and clippy
lint:
    @{{ bun }} {{ ts }}/build/cli.ts lint

# Check docs/ against docs/WRITING.md: size limits, headers, links, index, stale docs
docs-check:
    @{{ bun }} {{ ts }}/docs/check.ts

# Everything CI checks
ci: test test-san lint scripts::check

# Install every component that can be built here (asks for sudo when needed)
install:
    @{{ bun }} {{ ts }}/install/cli.ts install

# Remove every installed component
uninstall:
    @{{ bun }} {{ ts }}/install/cli.ts uninstall

# Go to the newest release (channel=stable) or main (channel=main), reinstall all, restart (restart=ask|yes|no)
[positional-arguments]
update *args:
    @{{ bun }} {{ ts }}/install/cli.ts update "$@"

# Render the brand kit's app icons (64 to 512 px) and social preview to PNG in build/branding/
branding:
    @{{ bun }} {{ ts }}/branding/render.ts

# Delete build output: the CMake trees in build/ and Cargo's target/ (install records are kept)
clean:
    @{{ bun }} {{ ts }}/build/cli.ts clean

# Print this checkout's version (a release, or how far past one it is)
version:
    @{{ bun }} {{ ts }}/release/version.ts

# Cut a release: `prepare X.Y.Z` bumps and drafts the changelog for a PR; `publish` tags it after merge
[positional-arguments]
release *args:
    @{{ bun }} {{ ts }}/release/cli.ts "$@"
