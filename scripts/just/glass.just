# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Glass. Run `just glass <recipe>` from the repository root.

import 'common.just'

# List the glass recipes
[private]
default:
    @just --list glass

# Build the KWin effect, its settings page and the Kogical.FluctusGlass QML module
build:
    @{{ bun }} {{ ts }}/build/cli.ts build glass

# Build and run the effect's unit tests
test:
    @{{ bun }} {{ ts }}/build/cli.ts test glass

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
test-san:
    @{{ bun }} {{ ts }}/build/cli.ts test-san glass

# Install the effect (asks for sudo when the prefix is not writable); then run `just glass enable`
install:
    @{{ bun }} {{ ts }}/install/cli.ts install glass

# Remove the installed effect (and turn it off first)
uninstall:
    @{{ bun }} {{ ts }}/install/cli.ts uninstall glass

# KWin never unloads a plugin: new code runs only after you log out and back in.
# Reinstall the effect and restart it in the running KWin (applies settings, resets state)
update:
    @{{ bun }} {{ ts }}/install/cli.ts update glass

# Restart the effect in the running KWin (it keeps the code KWin loaded at login)
reload:
    @{{ bun }} {{ ts }}/glass/effect.ts reload

# Turn the effect on, now and for future sessions
enable:
    @{{ bun }} {{ ts }}/glass/effect.ts enable

# Turn the effect off, now and for future sessions
disable:
    @{{ bun }} {{ ts }}/glass/effect.ts disable

# Run the freshly built effect in a nested, isolated KWin (`just glass nested --help` for options)
[no-cd]
[positional-arguments]
nested *args: build
    @{{ bun }} {{ ts }}/glass/nested.ts "$@"

# Score the effect against Apple's Liquid Glass reference images (`just glass parity --help`)
[no-cd]
[positional-arguments]
parity *args: build
    @{{ bun }} {{ ts }}/glass/parity/parity.ts "$@"

# A/B resource benchmark of the loaded effect vs stock blur in this session (~20 min; `--help`)
[no-cd]
[positional-arguments]
bench *args:
    @{{ bun }} {{ ts }}/glass/bench/bench.ts "$@"
