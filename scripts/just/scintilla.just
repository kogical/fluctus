# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0 OR MIT
#
# scintilla, the async connected-device discovery and battery crate. Run `just scintilla <recipe>` from the repository root.

set shell := ["bash", "-euo", "pipefail", "-c"]
set working-directory := '../..'

# List the scintilla recipes
[private]
default:
    @just --list scintilla

# Run unit tests across minimal, default, and all features
[group('scintilla')]
test:
    @bun scripts/ts/src/rust/cli.ts scintilla test

# Type-check minimal (core-only) and full feature sets
[group('scintilla')]
check:
    @bun scripts/ts/src/rust/cli.ts scintilla check

# Lint with clippy
[group('scintilla')]
lint:
    @bun scripts/ts/src/rust/cli.ts scintilla lint

# Build and open the API documentation
[group('scintilla')]
doc:
    @bun scripts/ts/src/rust/cli.ts scintilla doc
