// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Shader sources generated at build time by naga from the WGSL in `shaders/` (see build.rs).
// The engine needs only these targets: WGSL for `wgpu` (which itself lowers to Vulkan, Metal and
// DX12), and GLSL 330 core / GLSL ES 3.00 for the OpenGL backend the KWin effect uses.

/// Reflected GLSL uniform block and combined-sampler names, for binding by name in `gl_backend`.
pub mod gl_reflection {
    include!(concat!(env!("OUT_DIR"), "/gl_reflection.rs"));
}

/// Validated WGSL sources (for `wgpu` / WebGPU).
pub mod wgsl {
    pub const KAWASE_DOWN: &str = include_str!(concat!(env!("OUT_DIR"), "/kawase_down.wgsl"));
    pub const KAWASE_UP: &str = include_str!(concat!(env!("OUT_DIR"), "/kawase_up.wgsl"));
    pub const LIQUIDGLASS: &str = include_str!(concat!(env!("OUT_DIR"), "/liquidglass.wgsl"));
}

/// Desktop OpenGL 3.30 core GLSL sources.
pub mod glsl330 {
    pub const KAWASE_DOWN_VERT: &str =
        include_str!(concat!(env!("OUT_DIR"), "/kawase_down.glsl330.vert"));
    pub const KAWASE_DOWN_FRAG: &str =
        include_str!(concat!(env!("OUT_DIR"), "/kawase_down.glsl330.frag"));
    pub const KAWASE_UP_VERT: &str =
        include_str!(concat!(env!("OUT_DIR"), "/kawase_up.glsl330.vert"));
    pub const KAWASE_UP_FRAG: &str =
        include_str!(concat!(env!("OUT_DIR"), "/kawase_up.glsl330.frag"));
    pub const LIQUIDGLASS_VERT: &str =
        include_str!(concat!(env!("OUT_DIR"), "/liquidglass.glsl330.vert"));
    pub const LIQUIDGLASS_FRAG: &str =
        include_str!(concat!(env!("OUT_DIR"), "/liquidglass.glsl330.frag"));
}

/// OpenGL ES 3.00 GLSL sources.
pub mod gles300 {
    pub const KAWASE_DOWN_VERT: &str =
        include_str!(concat!(env!("OUT_DIR"), "/kawase_down.gles300.vert"));
    pub const KAWASE_DOWN_FRAG: &str =
        include_str!(concat!(env!("OUT_DIR"), "/kawase_down.gles300.frag"));
    pub const KAWASE_UP_VERT: &str =
        include_str!(concat!(env!("OUT_DIR"), "/kawase_up.gles300.vert"));
    pub const KAWASE_UP_FRAG: &str =
        include_str!(concat!(env!("OUT_DIR"), "/kawase_up.gles300.frag"));
    pub const LIQUIDGLASS_VERT: &str =
        include_str!(concat!(env!("OUT_DIR"), "/liquidglass.gles300.vert"));
    pub const LIQUIDGLASS_FRAG: &str =
        include_str!(concat!(env!("OUT_DIR"), "/liquidglass.gles300.frag"));
}

/// The optics functions lowered to GLSL for the Qt Quick module (`libs/liquidglass-qml`), which
/// commits a copy as `shaders/liquidglass_core.glsl`.
pub const QT_CORE_GLSL: &str = include_str!(concat!(env!("OUT_DIR"), "/liquidglass_core.glsl"));

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn targets_are_emitted() {
        assert!(wgsl::LIQUIDGLASS.contains("fn fs_main"));
        assert!(glsl330::LIQUIDGLASS_VERT.contains("#version 330 core"));
        assert!(glsl330::LIQUIDGLASS_FRAG.contains("#version 330 core"));
        assert!(gles300::LIQUIDGLASS_VERT.contains("#version 300 es"));
        assert!(gles300::LIQUIDGLASS_FRAG.contains("#version 300 es"));
    }

    fn check(vert: &[&str], frag: &[&str], blocks: &[&str], textures: &[&str], n_tex: usize) {
        assert!(!blocks.is_empty());
        assert_eq!(textures.len(), n_tex);
        for src in vert.iter().chain(frag) {
            assert!(
                blocks.iter().any(|b| src.contains(b)),
                "no reflected UBO block in:\n{src}"
            );
        }
        for src in frag {
            for tex in textures {
                assert!(
                    src.contains(tex),
                    "reflected sampler {tex} missing from:\n{src}"
                );
            }
        }
    }

    #[test]
    fn gl_reflection_matches_emitted_glsl() {
        use gl_reflection::*;
        check(
            &[glsl330::KAWASE_DOWN_VERT, gles300::KAWASE_DOWN_VERT],
            &[glsl330::KAWASE_DOWN_FRAG, gles300::KAWASE_DOWN_FRAG],
            KAWASE_DOWN_UBO_BLOCKS,
            KAWASE_DOWN_TEXTURES,
            1,
        );
        check(
            &[glsl330::KAWASE_UP_VERT, gles300::KAWASE_UP_VERT],
            &[glsl330::KAWASE_UP_FRAG, gles300::KAWASE_UP_FRAG],
            KAWASE_UP_UBO_BLOCKS,
            KAWASE_UP_TEXTURES,
            1,
        );
        check(
            &[glsl330::LIQUIDGLASS_VERT, gles300::LIQUIDGLASS_VERT],
            &[glsl330::LIQUIDGLASS_FRAG, gles300::LIQUIDGLASS_FRAG],
            LIQUIDGLASS_UBO_BLOCKS,
            LIQUIDGLASS_TEXTURES,
            2,
        );
    }

    /// The Qt Quick module commits the generated optics GLSL so it builds without Rust. Fails when
    /// that copy is stale; `just liquidglass qt-core` (LIQUIDGLASS_BLESS=1) rewrites it.
    #[test]
    fn qt_core_glsl_is_up_to_date() {
        let qt_module =
            std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("../../libs/liquidglass-qml");
        if !qt_module.join("CMakeLists.txt").is_file() {
            // Built outside the Fluctus tree (e.g. from a crate tarball): nothing to compare.
            return;
        }
        let path = qt_module.join("shaders/liquidglass_core.glsl");
        if matches!(
            std::env::var("LIQUIDGLASS_BLESS").as_deref(),
            Ok("1" | "true")
        ) {
            std::fs::write(&path, QT_CORE_GLSL).expect("writing liquidglass_core.glsl");
            return;
        }
        let committed = std::fs::read_to_string(&path)
            .unwrap_or_else(|e| panic!("{}: {e}; run `just liquidglass qt-core`", path.display()));
        assert!(
            committed == QT_CORE_GLSL,
            "{} is stale: run `just liquidglass qt-core` after changing shaders/optics.wgsl",
            path.display()
        );
    }
}
