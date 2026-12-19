# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Battery. Run `just battery <recipe>` from the repository root.

import 'common.just'

# List the battery recipes
[private]
default:
    @just --list battery

# Build the battery applet
build:
    @{{ bun }} {{ ts }}/build/cli.ts build battery

# Build and run the battery unit tests
test:
    @{{ bun }} {{ ts }}/build/cli.ts test battery

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
test-san:
    @{{ bun }} {{ ts }}/build/cli.ts test-san battery

# Install the battery applet (asks for sudo when the prefix is not writable)
install:
    @{{ bun }} {{ ts }}/install/cli.ts install battery

# Remove the installed battery applet
uninstall:
    @{{ bun }} {{ ts }}/install/cli.ts uninstall battery

# Reinstall and optionally restart plasmashell (restart=ask|yes|no)
[positional-arguments]
update *args:
    @{{ bun }} {{ ts }}/install/cli.ts update battery "$@"

# Open the installed battery applet in its own window, outside any panel
preview:
    @{{ bun }} {{ ts }}/plasma/preview.ts battery

# Play a fake-device scene in the installed widget for recording demos (start|reset|play|loop|stop)
[positional-arguments]
demo *args:
    @{{ bun }} {{ ts }}/demo/battery.ts "$@"
