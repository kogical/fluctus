// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// `particles` — framework-agnostic, zero-copy GPU particle and surface-accumulation engine
// powering Fluctus Particles. Shaders are authored once in WGSL and lowered at build time to
// Vulkan SPIR-V, WGSL, GLSL 330 core and GLSL ES 3.00.

pub mod air;
pub mod core;
pub mod occlusion;
pub mod rng;
pub mod shaders;
pub mod sim;
pub mod surface;

#[cfg(feature = "gl")]
pub mod gl_backend;

#[cfg(feature = "ffi")]
pub mod ffi;
