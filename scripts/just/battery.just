# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Battery. Run `just` here, or `just battery <recipe>` from the repository root.

import 'common.just'

applet := "com.kogical.fluctus.battery"

# List the battery recipes
[private]
default:
    @just --list

# Build the battery applet
build: (compile preset applet)

# Build and run the battery unit tests
test: (compile preset "test_battery_core") (ctest preset "battery")

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
test-san: (compile san_preset "test_battery_core") (ctest san_preset "battery")

# Install the battery applet (asks for sudo when the prefix is not writable)
install: build (install-component "battery")

# Remove the installed battery applet
uninstall: (uninstall-component "battery")

# Reinstall and optionally restart plasmashell (restart=ask|yes|no)
update restart="ask": (validate-restart restart) install (restart-plasmashell restart)

# Open the installed battery widget in its own window
preview:
    plasmawindowed {{ applet }}

# Play a fake-device scene in the installed widget for recording demos (start|reset|play|loop|stop)
demo action="play" countdown="3":
    "{{ root }}/extensions/battery/tools/demo.sh" {{ action }} {{ countdown }}
