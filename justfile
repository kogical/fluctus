# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus. Recipes live in scripts/just/*.just and only run the TypeScript scripts in
# scripts/ts/src with Bun; this file wires them together. The usual ones:
#
#   just install      build and install everything
#   just test         run every test
#   just dock update  rebuild and reinstall only the dock, then restart plasmashell
#
# Settings come from the environment: FLUCTUS_PREFIX (install prefix, default /usr) and
# FLUCTUS_PRESET (CMake preset, default release).

set shell := ["bash", "-euo", "pipefail", "-c"]

import 'scripts/just/build.just'
import 'scripts/just/install.just'
import 'scripts/just/release.just'
import 'scripts/just/docs.just'
import 'scripts/just/scripts.just'
import 'scripts/just/compat.just'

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
# Fluctus Particles, interactive desktop particles (Snow) for KWin and Plasma
mod particles 'scripts/just/particles.just'
# liquidglass, the Rust rendering engine behind Fluctus Glass
mod liquidglass 'scripts/just/liquidglass.just'
# scintilla, the standalone async device discovery and battery crate
mod scintilla 'scripts/just/scintilla.just'

# List available recipes
default:
    @just --list --list-submodules

# Explain and run a recipe (or list all recipes when called without arguments)
help *args:
    @just --explain {{ args }}
