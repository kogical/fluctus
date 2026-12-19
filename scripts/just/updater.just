# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Updater. Run `just` here, or `just updater <recipe>` from the repository root.

import 'common.just'

applet := "com.kogical.fluctus.updater"

# List the updater recipes
[private]
default:
    @just --list

# Build the updater applet
build: (compile preset applet)

# Build and run the updater unit & watcher tests
test: (compile preset "test_updater_core") (ctest preset "updater")

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
test-san: (compile san_preset "test_updater_core") (ctest san_preset "updater")

# Install the updater applet (asks for sudo when the prefix is not writable)
install: build (install-component "updater")

# Remove the installed updater applet
uninstall: (uninstall-component "updater")

# Reinstall and optionally restart plasmashell (restart=ask|yes|no)
update restart="ask": (validate-restart restart) install (restart-plasmashell restart)

# Open the installed updater widget in its own window
preview:
    plasmawindowed {{ applet }}
