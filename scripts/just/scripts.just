# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# The TypeScript scripts behind every recipe. Run `just scripts <recipe>` from the repository root.

import 'common.just'

set working-directory := '../ts'

# List the scripts recipes
[private]
default:
    @just --list scripts

# Install the scripts' type definitions (needed by `check`)
install:
    {{ bun }} install --frozen-lockfile

# Format the scripts
fmt:
    {{ bun }} fmt

# Check formatting, lint and types, then run the tests
check: install
    {{ bun }} fmt --check
    {{ bun }} lint --type-aware
    {{ bun }} check
    {{ bun }} test
