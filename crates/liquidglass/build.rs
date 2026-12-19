// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Build-time shader codegen, all through `naga` (no external shader compiler):
//   1. Each WGSL entry shader is assembled from `shaders/`, splicing in shared files at
//      `// #include "<file>"` lines (WGSL has no include of its own).
//   2. naga validates it and emits WGSL (wgpu), GLSL 330 core and GLSL ES 3.00 (KWin via glow),
//      plus the reflected GLSL uniform block and sampler names for `gl_backend.rs`.
//   3. naga lowers `shaders/optics.wgsl` to GLSL for the Qt Quick module in libs/liquidglass-qml.
//      The committed copy there is checked against this output by `cargo test`.
//   4. `cbindgen` regenerates `include/liquidglass.h` when the `ffi` feature is enabled.

use std::env;
use std::fs;
use std::path::{Path, PathBuf};

use naga::back::{glsl, wgsl};
use naga::front::wgsl as wgsl_in;
use naga::valid::{Capabilities, ModuleInfo, ValidationFlags, Validator};

const INCLUDE_PREFIX: &str = "// #include \"";

/// Splices `// #include "<file>"` lines with the named file from `dir` (one level deep).
fn assemble(dir: &Path, name: &str) -> String {
    let src = fs::read_to_string(dir.join(name)).unwrap_or_else(|e| panic!("reading {name}: {e}"));
    let mut out = String::with_capacity(src.len() * 2);
    for line in src.lines() {
        match line
            .trim()
            .strip_prefix(INCLUDE_PREFIX)
            .and_then(|r| r.strip_suffix('"'))
        {
            Some(inc) => {
                let body = fs::read_to_string(dir.join(inc))
                    .unwrap_or_else(|e| panic!("{name}: cannot include {inc}: {e}"));
                assert!(
                    !body.lines().any(|l| l.trim().starts_with(INCLUDE_PREFIX)),
                    "{inc}: nested includes are not supported"
                );
                let body = body.trim_end_matches('\n');
                out.push_str(&format!(
                    "// ---- begin {inc} ----\n{body}\n// ---- end {inc} ----\n"
                ));
            }
            None => {
                out.push_str(line);
                out.push('\n');
            }
        }
    }
    out
}

fn parse_and_validate(name: &str, src: &str) -> (naga::Module, ModuleInfo) {
    let module = wgsl_in::parse_str(src)
        .unwrap_or_else(|e| panic!("WGSL parse failed for {name}: {}", e.emit_to_string(src)));
    let info = Validator::new(ValidationFlags::all(), Capabilities::empty())
        .validate(&module)
        .unwrap_or_else(|e| {
            panic!(
                "naga validation failed for {name}: {}",
                e.emit_to_string(src)
            )
        });
    (module, info)
}

fn write_glsl(
    module: &naga::Module,
    info: &ModuleInfo,
    version: glsl::Version,
    stage: naga::ShaderStage,
    entry: &str,
) -> (String, glsl::ReflectionInfo) {
    let mut out = String::new();
    let opts = glsl::Options {
        version,
        writer_flags: glsl::WriterFlags::empty(),
        ..Default::default()
    };
    let pipeline = glsl::PipelineOptions {
        shader_stage: stage,
        entry_point: entry.to_string(),
        multiview: None,
    };
    let mut writer = glsl::Writer::new(
        &mut out,
        module,
        info,
        &opts,
        &pipeline,
        naga::proc::BoundsCheckPolicies::default(),
    )
    .unwrap_or_else(|e| panic!("GLSL {version:?} writer init failed for {entry}: {e:?}"));
    let reflection = writer
        .write()
        .unwrap_or_else(|e| panic!("GLSL {version:?} emit failed for {entry}: {e:?}"));
    (out, reflection)
}

/// Uniform block and combined-sampler names the GL backend binds by name.
struct GlReflection {
    ubo_blocks: Vec<String>,
    textures: Vec<String>,
}

fn compile_shader(name: &str, src: &str, out_dir: &Path) -> GlReflection {
    let (module, info) = parse_and_validate(name, src);

    let wgsl_out = wgsl::write_string(&module, &info, wgsl::WriterFlags::empty())
        .unwrap_or_else(|e| panic!("WGSL emit failed for {name}: {e:?}"));
    fs::write(out_dir.join(format!("{name}.wgsl")), wgsl_out).unwrap();

    let mut refl = GlReflection {
        ubo_blocks: Vec::new(),
        textures: Vec::new(),
    };
    for (suffix, version) in [
        ("glsl330", glsl::Version::Desktop(330)),
        (
            "gles300",
            glsl::Version::Embedded {
                version: 300,
                is_webgl: false,
            },
        ),
    ] {
        let mut textures: Vec<((u32, u32), String)> = Vec::new();
        let mut blocks: Vec<String> = Vec::new();
        for (ext, stage, entry) in [
            ("vert", naga::ShaderStage::Vertex, "vs_main"),
            ("frag", naga::ShaderStage::Fragment, "fs_main"),
        ] {
            let (glsl_src, r) = write_glsl(&module, &info, version, stage, entry);
            blocks.extend(r.uniforms.values().cloned());
            for (glsl_name, mapping) in &r.texture_mapping {
                let binding = module.global_variables[mapping.texture]
                    .binding
                    .as_ref()
                    .map_or((u32::MAX, u32::MAX), |b| (b.group, b.binding));
                textures.push((binding, glsl_name.clone()));
            }
            fs::write(out_dir.join(format!("{name}.{suffix}.{ext}")), glsl_src).unwrap();
        }
        blocks.sort();
        blocks.dedup();
        textures.sort();
        textures.dedup();
        let textures: Vec<String> = textures.into_iter().map(|(_, n)| n).collect();
        // gl_backend.rs uses one set of names for both GL flavours: they must agree.
        if suffix == "glsl330" {
            refl = GlReflection {
                ubo_blocks: blocks,
                textures,
            };
        } else {
            assert_eq!(
                refl.ubo_blocks, blocks,
                "{name}: GLSL 330 and GLES 300 uniform block names differ"
            );
            assert_eq!(
                refl.textures, textures,
                "{name}: GLSL 330 and GLES 300 sampler names differ"
            );
        }
    }
    refl
}

fn write_gl_reflection(out_dir: &Path, entries: &[(&str, GlReflection)]) {
    let mut code = String::from("// Generated by build.rs from naga's GLSL reflection.\n");
    for (name, refl) in entries {
        let upper = name.to_ascii_uppercase();
        code.push_str(&format!(
            "pub const {upper}_UBO_BLOCKS: &[&str] = &{:?};\n",
            refl.ubo_blocks
        ));
        code.push_str(&format!(
            "pub const {upper}_TEXTURES: &[&str] = &{:?};\n",
            refl.textures
        ));
    }
    fs::write(out_dir.join("gl_reflection.rs"), code).unwrap();
}

/// Lowers the optics functions to a GLSL snippet with no `#version`, bindings or entry point, for
/// the Qt Quick shader to inline (see libs/liquidglass-qml/shaders/liquidglass.frag).
fn qt_core_glsl(shaders_dir: &Path) -> String {
    // naga writes a function only for a concrete entry point; this one is dropped afterwards.
    let src = format!(
        "{}\n@fragment\nfn lg_core_anchor() -> @location(0) vec4<f32> {{ return vec4<f32>(0.0); }}\n",
        fs::read_to_string(shaders_dir.join("optics.wgsl")).unwrap()
    );
    let (module, info) = parse_and_validate("optics.wgsl", &src);
    let (glsl_src, _) = write_glsl(
        &module,
        &info,
        glsl::Version::Desktop(440),
        naga::ShaderStage::Fragment,
        "lg_core_anchor",
    );

    let mut body = String::new();
    for line in glsl_src.lines() {
        if line.starts_with("void main()") {
            break;
        }
        if line.starts_with("#version")
            || line.starts_with("precision ")
            || line.starts_with("layout(")
        {
            continue;
        }
        body.push_str(line);
        body.push('\n');
    }
    for forbidden in ["uniform ", "layout(", "lg_core_anchor", "_fs2p_"] {
        assert!(
            !body.contains(forbidden),
            "Qt core GLSL unexpectedly contains `{forbidden}`:\n{body}"
        );
    }
    // The Qt host calls these by name: fail here if naga ever renames one.
    for required in [
        "struct LgParams",
        "struct LgGeom",
        "LgGeom compute_geometry(",
        "vec2 refraction_offset(",
        "vec2 dispersion_offset(",
        "vec3 cauchy_blend(",
        "vec3 grade_bg(",
        "vec4 shade_glass(",
    ] {
        assert!(
            body.contains(required),
            "Qt core GLSL is missing `{required}`:\n{body}"
        );
    }
    format!(
        "// SPDX-FileCopyrightText: 2026 Kogical\n\
         // SPDX-License-Identifier: Apache-2.0\n\
         //\n\
         // GENERATED from crates/liquidglass/shaders/optics.wgsl by naga. Do not edit by hand:\n\
         // change optics.wgsl, then run `just liquidglass qt-core`.\n\
         // liquidglass.frag inlines this file before qsb compiles it.\n\
         {}",
        body.trim_start_matches('\n')
    )
}

fn main() {
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
    let shaders_dir = manifest_dir.join("shaders");

    println!("cargo:rerun-if-changed={}", shaders_dir.display());
    for entry in fs::read_dir(&shaders_dir).unwrap() {
        println!("cargo:rerun-if-changed={}", entry.unwrap().path().display());
    }

    let mut reflections = Vec::new();
    for name in ["kawase_down", "kawase_up", "liquidglass"] {
        let src = assemble(&shaders_dir, &format!("{name}.wgsl"));
        reflections.push((name, compile_shader(name, &src, &out_dir)));
    }
    write_gl_reflection(&out_dir, &reflections);
    fs::write(
        out_dir.join("liquidglass_core.glsl"),
        qt_core_glsl(&shaders_dir),
    )
    .unwrap();

    // Generate C header when `ffi` feature is enabled.
    println!("cargo:rerun-if-changed=cbindgen.toml");
    println!("cargo:rerun-if-changed=src/core.rs");
    println!("cargo:rerun-if-changed=src/ffi.rs");
    if env::var_os("CARGO_FEATURE_FFI").is_some() {
        let include_dir = manifest_dir.join("include");
        fs::create_dir_all(&include_dir).unwrap();
        let config = cbindgen::Config::from_file(manifest_dir.join("cbindgen.toml")).unwrap();
        cbindgen::Builder::new()
            .with_crate(&manifest_dir)
            .with_config(config)
            .generate()
            .expect("cbindgen failed to generate include/liquidglass.h")
            .write_to_file(include_dir.join("liquidglass.h"));
    }
}
