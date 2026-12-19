# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0 OR MIT
#
# scintilla, the async connected-device discovery and battery crate. Run `just scintilla <recipe>` from the repository root.

import 'common.just'

# List the scintilla recipes
[private]
default:
    @just --list scintilla

# Run unit tests across minimal, default, and all features
test:
    @{{ bun }} {{ ts }}/rust/cli.ts scintilla test

# Type-check minimal (core-only) and full feature sets
check:
    @{{ bun }} {{ ts }}/rust/cli.ts scintilla check

# Lint with clippy
lint:
    @{{ bun }} {{ ts }}/rust/cli.ts scintilla lint

# Build and open the API documentation
doc:
    @{{ bun }} {{ ts }}/rust/cli.ts scintilla doc
