# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Updater. Run `just updater <recipe>` from the repository root.

import 'common.just'

# List the updater recipes
[private]
default:
    @just --list updater

# Build the updater applet
build:
    @{{ bun }} {{ ts }}/build/cli.ts build updater

# Build and run the updater unit tests
test:
    @{{ bun }} {{ ts }}/build/cli.ts test updater

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
test-san:
    @{{ bun }} {{ ts }}/build/cli.ts test-san updater

# Install the updater applet (asks for sudo when the prefix is not writable)
install:
    @{{ bun }} {{ ts }}/install/cli.ts install updater

# Remove the installed updater applet
uninstall:
    @{{ bun }} {{ ts }}/install/cli.ts uninstall updater

# Reinstall and optionally restart plasmashell (restart=ask|yes|no)
[positional-arguments]
update *args:
    @{{ bun }} {{ ts }}/install/cli.ts update updater "$@"

# Open the installed updater applet in its own window, outside any panel
preview:
    @{{ bun }} {{ ts }}/plasma/preview.ts updater
