# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Dock. Run `just dock <recipe>` from the repository root.

import 'common.just'

# List the dock recipes
[private]
default:
    @just --list dock

# Build the dock applet
build:
    @{{ bun }} {{ ts }}/build/cli.ts build dock

# Build and run the dock unit tests
test:
    @{{ bun }} {{ ts }}/build/cli.ts test dock

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
test-san:
    @{{ bun }} {{ ts }}/build/cli.ts test-san dock

# Install the dock applet (asks for sudo when the prefix is not writable)
install:
    @{{ bun }} {{ ts }}/install/cli.ts install dock

# Remove the installed dock applet
uninstall:
    @{{ bun }} {{ ts }}/install/cli.ts uninstall dock

# Reinstall, move panels off the legacy applet id, and restart plasmashell (restart=ask|yes|no)
[positional-arguments]
update *args:
    @{{ bun }} {{ ts }}/install/cli.ts update dock "$@"

# Open the installed dock applet in its own window, outside any panel
preview:
    @{{ bun }} {{ ts }}/plasma/preview.ts dock

# Fill a progress bar on one dock icon for recording demos; its preview ripples when it ends
[positional-arguments]
demo *args:
    @{{ bun }} {{ ts }}/demo/dock.ts "$@"
