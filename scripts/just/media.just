# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Media. Run `just media <recipe>` from the repository root.

import 'common.just'

# List the media recipes
[private]
default:
    @just --list media

# Build the media applet
build:
    @{{ bun }} {{ ts }}/build/cli.ts build media

# Build and run the media unit tests
test:
    @{{ bun }} {{ ts }}/build/cli.ts test media

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
test-san:
    @{{ bun }} {{ ts }}/build/cli.ts test-san media

# Install the media applet (asks for sudo when the prefix is not writable)
install:
    @{{ bun }} {{ ts }}/install/cli.ts install media

# Remove the installed media applet
uninstall:
    @{{ bun }} {{ ts }}/install/cli.ts uninstall media

# Reinstall and optionally restart plasmashell (restart=ask|yes|no)
[positional-arguments]
update *args:
    @{{ bun }} {{ ts }}/install/cli.ts update media "$@"

# Open the installed media applet in its own window, outside any panel
preview:
    @{{ bun }} {{ ts }}/plasma/preview.ts media
