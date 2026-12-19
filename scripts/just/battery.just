# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Battery. Run `just battery <recipe>` from the repository root.

set shell := ["bash", "-euo", "pipefail", "-c"]
set working-directory := '../..'

# List the battery recipes
[private]
default:
    @just --list battery

# Build the battery applet
[group('battery')]
build:
    @bun scripts/ts/src/build/cli.ts build battery

# Build and run the battery unit tests
[group('battery')]
test:
    @bun scripts/ts/src/build/cli.ts test battery

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
[group('battery')]
test-san:
    @bun scripts/ts/src/build/cli.ts test-san battery

# Install the battery applet (asks for sudo when the prefix is not writable)
[group('battery')]
install:
    @bun scripts/ts/src/install/cli.ts install battery

# Remove the installed battery applet
[group('battery')]
uninstall:
    @bun scripts/ts/src/install/cli.ts uninstall battery

# Reinstall and optionally restart plasmashell (restart=ask|yes|no)
[group('battery')]
[positional-arguments]
update *args:
    @bun scripts/ts/src/install/cli.ts update battery "$@"

# Open the installed battery applet in its own window, outside any panel
[group('battery')]
preview:
    @bun scripts/ts/src/plasma/preview.ts battery

# Play a fake-device scene in the installed widget for recording demos (start|reset|play|loop|stop)
[group('battery')]
[positional-arguments]
demo *args:
    @bun scripts/ts/src/demo/battery.ts "$@"
