// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Shader sources generated at build time by naga from the WGSL in `shaders/` (see build.rs).
// Emits Vulkan SPIR-V, WGSL, GLSL 330 core and GLSL ES 3.00 from a single WGSL source.

/// Reflected GLSL uniform block names, for binding by name in `gl_backend`.
pub mod gl_reflection {
    include!(concat!(env!("OUT_DIR"), "/gl_reflection.rs"));
}

/// Validated WGSL sources (for `wgpu` / WebGPU).
pub mod wgsl {
    pub const FLAKES: &str = include_str!(concat!(env!("OUT_DIR"), "/flakes.wgsl"));
    pub const SNOWCAP: &str = include_str!(concat!(env!("OUT_DIR"), "/snowcap.wgsl"));
    pub const HIGHLIGHT: &str = include_str!(concat!(env!("OUT_DIR"), "/highlight.wgsl"));
}

/// Validated Vulkan SPIR-V binaries (little-endian `u32` words), ready for an `ash` Vulkan backend.
pub mod spirv {
    pub const FLAKES_VERT: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/flakes.vert.spv"));
    pub const FLAKES_FRAG: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/flakes.frag.spv"));
    pub const SNOWCAP_VERT: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/snowcap.vert.spv"));
    pub const SNOWCAP_FRAG: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/snowcap.frag.spv"));
    pub const HIGHLIGHT_VERT: &[u8] =
        include_bytes!(concat!(env!("OUT_DIR"), "/highlight.vert.spv"));
    pub const HIGHLIGHT_FRAG: &[u8] =
        include_bytes!(concat!(env!("OUT_DIR"), "/highlight.frag.spv"));
}

/// Desktop OpenGL 3.30 core GLSL sources.
pub mod glsl330 {
    pub const FLAKES_VERT: &str = include_str!(concat!(env!("OUT_DIR"), "/flakes.glsl330.vert"));
    pub const FLAKES_FRAG: &str = include_str!(concat!(env!("OUT_DIR"), "/flakes.glsl330.frag"));
    pub const SNOWCAP_VERT: &str = include_str!(concat!(env!("OUT_DIR"), "/snowcap.glsl330.vert"));
    pub const SNOWCAP_FRAG: &str = include_str!(concat!(env!("OUT_DIR"), "/snowcap.glsl330.frag"));
    pub const HIGHLIGHT_VERT: &str =
        include_str!(concat!(env!("OUT_DIR"), "/highlight.glsl330.vert"));
    pub const HIGHLIGHT_FRAG: &str =
        include_str!(concat!(env!("OUT_DIR"), "/highlight.glsl330.frag"));
}

/// OpenGL ES 3.00 GLSL sources.
pub mod gles300 {
    pub const FLAKES_VERT: &str = include_str!(concat!(env!("OUT_DIR"), "/flakes.gles300.vert"));
    pub const FLAKES_FRAG: &str = include_str!(concat!(env!("OUT_DIR"), "/flakes.gles300.frag"));
    pub const SNOWCAP_VERT: &str = include_str!(concat!(env!("OUT_DIR"), "/snowcap.gles300.vert"));
    pub const SNOWCAP_FRAG: &str = include_str!(concat!(env!("OUT_DIR"), "/snowcap.gles300.frag"));
    pub const HIGHLIGHT_VERT: &str =
        include_str!(concat!(env!("OUT_DIR"), "/highlight.gles300.vert"));
    pub const HIGHLIGHT_FRAG: &str =
        include_str!(concat!(env!("OUT_DIR"), "/highlight.gles300.frag"));
}

#[cfg(test)]
mod tests {
    use super::*;

    const SPIRV_MAGIC: [u8; 4] = 0x0723_0203u32.to_le_bytes();

    #[test]
    fn all_shader_targets_are_emitted_and_valid() {
        for (name, bytes) in [
            ("flakes.vert", spirv::FLAKES_VERT),
            ("flakes.frag", spirv::FLAKES_FRAG),
            ("snowcap.vert", spirv::SNOWCAP_VERT),
            ("snowcap.frag", spirv::SNOWCAP_FRAG),
            ("highlight.vert", spirv::HIGHLIGHT_VERT),
            ("highlight.frag", spirv::HIGHLIGHT_FRAG),
        ] {
            assert!(bytes.len() >= 20, "{name}: SPIR-V too short");
            assert_eq!(bytes.len() % 4, 0, "{name}: SPIR-V not 4-byte aligned");
            assert_eq!(&bytes[0..4], &SPIRV_MAGIC, "{name}: invalid SPIR-V magic");
        }

        assert!(wgsl::FLAKES.contains("fn fs_main"));
        assert!(wgsl::SNOWCAP.contains("fn fs_main"));
        assert!(wgsl::HIGHLIGHT.contains("fn fs_main"));

        assert!(glsl330::FLAKES_VERT.contains("#version 330 core"));
        assert!(glsl330::SNOWCAP_FRAG.contains("#version 330 core"));
        assert!(glsl330::HIGHLIGHT_FRAG.contains("#version 330 core"));
        assert!(gles300::FLAKES_VERT.contains("#version 300 es"));
        assert!(gles300::SNOWCAP_FRAG.contains("#version 300 es"));
        assert!(gles300::HIGHLIGHT_FRAG.contains("#version 300 es"));
    }

    #[test]
    fn gl_reflection_matches_emitted_glsl() {
        for (blocks, sources) in [
            (
                gl_reflection::FLAKES_UBO_BLOCKS,
                [
                    glsl330::FLAKES_VERT,
                    glsl330::FLAKES_FRAG,
                    gles300::FLAKES_VERT,
                    gles300::FLAKES_FRAG,
                ],
            ),
            (
                gl_reflection::SNOWCAP_UBO_BLOCKS,
                [
                    glsl330::SNOWCAP_VERT,
                    glsl330::SNOWCAP_FRAG,
                    gles300::SNOWCAP_VERT,
                    gles300::SNOWCAP_FRAG,
                ],
            ),
            (
                gl_reflection::HIGHLIGHT_UBO_BLOCKS,
                [
                    glsl330::HIGHLIGHT_VERT,
                    glsl330::HIGHLIGHT_FRAG,
                    gles300::HIGHLIGHT_VERT,
                    gles300::HIGHLIGHT_FRAG,
                ],
            ),
        ] {
            assert!(!blocks.is_empty());
            for src in sources {
                assert!(
                    blocks.iter().any(|b| src.contains(b)),
                    "reflected UBO block missing from:\n{src}"
                );
            }
        }
    }
}
