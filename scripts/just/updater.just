# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Updater. Run `just updater <recipe>` from the repository root.

set shell := ["bash", "-euo", "pipefail", "-c"]
set working-directory := '../..'

# List the updater recipes
[private]
default:
    @just --list updater

# Build the updater applet
[group('updater')]
build:
    @bun scripts/ts/src/build/cli.ts build updater

# Build and run the updater unit tests
[group('updater')]
test:
    @bun scripts/ts/src/build/cli.ts test updater

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
[group('updater')]
test-san:
    @bun scripts/ts/src/build/cli.ts test-san updater

# Install the updater applet (asks for sudo when the prefix is not writable)
[group('updater')]
install:
    @bun scripts/ts/src/install/cli.ts install updater

# Remove the installed updater applet
[group('updater')]
uninstall:
    @bun scripts/ts/src/install/cli.ts uninstall updater

# Reinstall and optionally restart plasmashell (restart=ask|yes|no)
[group('updater')]
[positional-arguments]
update *args:
    @bun scripts/ts/src/install/cli.ts update updater "$@"

# Open the installed updater applet in its own window, outside any panel
[group('updater')]
preview:
    @bun scripts/ts/src/plasma/preview.ts updater
