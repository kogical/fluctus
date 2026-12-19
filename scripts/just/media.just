# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Media. Run `just media <recipe>` from the repository root.

set shell := ["bash", "-euo", "pipefail", "-c"]
set working-directory := '../..'

# List the media recipes
[private]
default:
    @just --list media

# Build the media applet
[group('media')]
build:
    @bun scripts/ts/src/build/cli.ts build media

# Build and run the media unit tests
[group('media')]
test:
    @bun scripts/ts/src/build/cli.ts test media

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
[group('media')]
test-san:
    @bun scripts/ts/src/build/cli.ts test-san media

# Install the media applet (asks for sudo when the prefix is not writable)
[group('media')]
install:
    @bun scripts/ts/src/install/cli.ts install media

# Remove the installed media applet
[group('media')]
uninstall:
    @bun scripts/ts/src/install/cli.ts uninstall media

# Reinstall and optionally restart plasmashell (restart=ask|yes|no)
[group('media')]
[positional-arguments]
update *args:
    @bun scripts/ts/src/install/cli.ts update media "$@"

# Open the installed media applet in its own window, outside any panel
[group('media')]
preview:
    @bun scripts/ts/src/plasma/preview.ts media
