# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# liquidglass, the Rust rendering engine behind Fluctus Glass. Run `just liquidglass <recipe>` from the repository root.

set shell := ["bash", "-euo", "pipefail", "-c"]
set working-directory := '../..'

# List the liquidglass recipes
[private]
default:
    @just --list liquidglass

# Run the unit tests (CPU core and shader code generation)
[group('liquidglass')]
test:
    @bun scripts/ts/src/rust/cli.ts liquidglass test

# Also run the headless GPU tests (needs a working Vulkan or OpenGL driver)
[group('liquidglass')]
test-gpu:
    @bun scripts/ts/src/rust/cli.ts liquidglass test-gpu

# Type-check the OpenGL backend and C ABI that the KWin effect links
[group('liquidglass')]
check:
    @bun scripts/ts/src/rust/cli.ts liquidglass check

# Lint with clippy
[group('liquidglass')]
lint:
    @bun scripts/ts/src/rust/cli.ts liquidglass lint

# Regenerate the C header include/liquidglass.h
[group('liquidglass')]
header:
    @bun scripts/ts/src/rust/cli.ts liquidglass header

# Regenerate libs/liquidglass-qml/shaders/liquidglass_core.glsl from shaders/optics.wgsl
[group('liquidglass')]
qt-core:
    @bun scripts/ts/src/rust/cli.ts liquidglass qt-core

# Build and open the API documentation
[group('liquidglass')]
doc:
    @bun scripts/ts/src/rust/cli.ts liquidglass doc
