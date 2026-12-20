# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Particles (KWin effect + Desktop Effects KCM + Rust `particles` engine).
# Run `just particles <recipe>` from the repository root.

set shell := ["bash", "-euo", "pipefail", "-c"]
set working-directory := '../..'

# List the particles recipes
[private]
default:
    @just --list particles

# Build the KWin effect and its Desktop Effects settings page
[group('particles')]
build:
    @bun scripts/ts/src/build/cli.ts build particles

# Build and run the Rust crate and C++ logic unit tests
[group('particles')]
test:
    @bun scripts/ts/src/rust/cli.ts particles test
    @bun scripts/ts/src/build/cli.ts test particles

# Same C++ tests under AddressSanitizer + UndefinedBehaviorSanitizer
[group('particles')]
test-san:
    @bun scripts/ts/src/build/cli.ts test-san particles

# Lint the Rust `particles` crate with clippy
[group('particles')]
lint:
    @bun scripts/ts/src/rust/cli.ts particles lint

# Regenerate the C header crates/particles/include/particles.h
[group('particles')]
header:
    @bun scripts/ts/src/rust/cli.ts particles header

# Install the KWin effect and settings page (asks for sudo when prefix is not writable)
[group('particles')]
install:
    @bun scripts/ts/src/install/cli.ts install particles

# Remove the installed effect and settings page (turns off the KWin effect first)
[group('particles')]
uninstall:
    @bun scripts/ts/src/install/cli.ts uninstall particles

# Reinstall and restart the effect (new KWin code runs only after logging out and in)
[group('particles')]
update:
    @bun scripts/ts/src/install/cli.ts update particles

# Restart the effect in the running KWin
[group('particles')]
reload:
    @bun scripts/ts/src/particles/effect.ts reload

# Turn the effect on, now and for future sessions
[group('particles')]
enable:
    @bun scripts/ts/src/particles/effect.ts enable

# Turn the effect off, now and for future sessions
[group('particles')]
disable:
    @bun scripts/ts/src/particles/effect.ts disable

# Run the freshly built effect in a nested, isolated KWin (`just particles nested --help`)
[group('particles')]
[no-cd]
[positional-arguments]
nested *args: build
    @bun "{{ source_directory() }}/../ts/src/particles/nested.ts" "$@"
