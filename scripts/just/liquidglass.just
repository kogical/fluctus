# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# liquidglass, the Rust rendering engine behind Fluctus Glass. Run `just liquidglass <recipe>` from the repository root.

import 'common.just'

# List the liquidglass recipes
[private]
default:
    @just --list liquidglass

# Run the unit tests (CPU core and shader code generation)
test:
    @{{ bun }} {{ ts }}/rust/cli.ts liquidglass test

# Also run the headless GPU tests (needs a working Vulkan or OpenGL driver)
test-gpu:
    @{{ bun }} {{ ts }}/rust/cli.ts liquidglass test-gpu

# Type-check the OpenGL backend and C ABI that the KWin effect links
check:
    @{{ bun }} {{ ts }}/rust/cli.ts liquidglass check

# Lint with clippy
lint:
    @{{ bun }} {{ ts }}/rust/cli.ts liquidglass lint

# Regenerate the C header include/liquidglass.h
header:
    @{{ bun }} {{ ts }}/rust/cli.ts liquidglass header

# Regenerate libs/liquidglass-qml/shaders/liquidglass_core.glsl from shaders/optics.wgsl
qt-core:
    @{{ bun }} {{ ts }}/rust/cli.ts liquidglass qt-core

# Build and open the API documentation
doc:
    @{{ bun }} {{ ts }}/rust/cli.ts liquidglass doc
