# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Dock. Run `just dock <recipe>` from the repository root.

set shell := ["bash", "-euo", "pipefail", "-c"]
set working-directory := '../..'

# List the dock recipes
[private]
default:
    @just --list dock

# Build the dock applet
[group('dock')]
build:
    @bun scripts/ts/src/build/cli.ts build dock

# Build and run the dock unit tests
[group('dock')]
test:
    @bun scripts/ts/src/build/cli.ts test dock

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
[group('dock')]
test-san:
    @bun scripts/ts/src/build/cli.ts test-san dock

# Install the dock applet (asks for sudo when the prefix is not writable)
[group('dock')]
install:
    @bun scripts/ts/src/install/cli.ts install dock

# Remove the installed dock applet
[group('dock')]
uninstall:
    @bun scripts/ts/src/install/cli.ts uninstall dock

# Reinstall, move panels off the legacy applet id, and restart plasmashell (restart=ask|yes|no)
[group('dock')]
[positional-arguments]
update *args:
    @bun scripts/ts/src/install/cli.ts update dock "$@"

# Open the installed dock applet in its own window, outside any panel
[group('dock')]
preview:
    @bun scripts/ts/src/plasma/preview.ts dock

# Fill a progress bar on one dock icon for recording demos; its preview ripples when it ends
[group('dock')]
[positional-arguments]
demo *args:
    @bun scripts/ts/src/demo/dock.ts "$@"
