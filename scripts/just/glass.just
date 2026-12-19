# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Glass. Run `just glass <recipe>` from the repository root.

set shell := ["bash", "-euo", "pipefail", "-c"]
set working-directory := '../..'

# List the glass recipes
[private]
default:
    @just --list glass

# Build the KWin effect, its settings page and the Kogical.FluctusGlass QML module
[group('glass')]
build:
    @bun scripts/ts/src/build/cli.ts build glass

# Build and run the effect's unit tests
[group('glass')]
test:
    @bun scripts/ts/src/build/cli.ts test glass

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
[group('glass')]
test-san:
    @bun scripts/ts/src/build/cli.ts test-san glass

# Install the effect (asks for sudo when the prefix is not writable); then run `just glass enable`
[group('glass')]
install:
    @bun scripts/ts/src/install/cli.ts install glass

# Remove the installed effect (and turn it off first)
[group('glass')]
uninstall:
    @bun scripts/ts/src/install/cli.ts uninstall glass

# Reinstall the effect and restart it in KWin (new code runs only after logging out and in)
[group('glass')]
update:
    @bun scripts/ts/src/install/cli.ts update glass

# Restart the effect in the running KWin (it keeps the code KWin loaded at login)
[group('glass')]
reload:
    @bun scripts/ts/src/glass/effect.ts reload

# Turn the effect on, now and for future sessions
[group('glass')]
enable:
    @bun scripts/ts/src/glass/effect.ts enable

# Turn the effect off, now and for future sessions
[group('glass')]
disable:
    @bun scripts/ts/src/glass/effect.ts disable

# Run the freshly built effect in a nested, isolated KWin (`just glass nested --help` for options)
[group('glass')]
[no-cd]
[positional-arguments]
nested *args: build
    @bun "{{ source_directory() }}/../ts/src/glass/nested.ts" "$@"

# Score the effect against Apple's Liquid Glass reference images (`just glass parity --help`)
[group('glass')]
[no-cd]
[positional-arguments]
parity *args: build
    @bun "{{ source_directory() }}/../ts/src/glass/parity/parity.ts" "$@"

# A/B resource benchmark of the loaded effect vs stock blur in this session (~20 min; `--help`)
[group('glass')]
[no-cd]
[positional-arguments]
bench *args:
    @bun "{{ source_directory() }}/../ts/src/glass/bench/bench.ts" "$@"
