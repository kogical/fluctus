# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# Fluctus Media. Run `just` here, or `just media <recipe>` from the repository root.

import 'common.just'

applet := "com.kogical.fluctus.media"

# List the media recipes
[private]
default:
    @just --list

# Build the media applet
build: (compile preset applet)

# Build and run the media unit tests
test: (compile preset "test_media_core") (ctest preset "media")

# Same tests under AddressSanitizer + UndefinedBehaviorSanitizer
test-san: (compile san_preset "test_media_core") (ctest san_preset "media")

# Install the media applet (asks for sudo when the prefix is not writable)
install: build (install-component "media")

# Remove the installed media applet
uninstall: (uninstall-component "media")

# Reinstall and optionally restart plasmashell (restart=ask|yes|no)
update restart="ask": (validate-restart restart) install (restart-plasmashell restart)

# Open the installed media widget in its own window
preview:
    plasmawindowed {{ applet }}
