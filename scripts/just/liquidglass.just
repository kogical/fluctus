# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: Apache-2.0
#
# liquidglass, the Rust rendering engine. Run `just` here, or `just liquidglass <recipe>` from
# the repository root. Builds share the workspace's target/ directory with CMake.

import 'common.just'

set working-directory := '../../crates/liquidglass'

# List the engine recipes
[private]
default:
    @just --list

# Run the unit tests (CPU core and shader code generation)
test:
    cargo test --locked

# Also run the headless GPU tests (needs a working Vulkan or OpenGL driver)
test-gpu:
    cargo test --locked --features wgpu

# Type-check the OpenGL backend and C ABI that the KWin effect links
check:
    cargo check --locked --no-default-features --features gl,ffi

# Lint with clippy
lint:
    cargo clippy --locked --no-default-features --features gl,ffi

# Regenerate the C header include/liquidglass.h
header:
    cargo build --locked --no-default-features --features ffi

# Regenerate libs/liquidglass-qml/shaders/liquidglass_core.glsl from shaders/optics.wgsl
qt-core:
    LIQUIDGLASS_BLESS=1 cargo test --locked --lib qt_core_glsl_is_up_to_date

# Build and open the API documentation
doc:
    cargo doc --locked --no-deps --features gl,ffi,wgpu --open
