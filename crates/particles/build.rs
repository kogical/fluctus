// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Build-time shader codegen through `naga` (no external shader compiler):
//   1. Each WGSL shader in `shaders/` is parsed and validated once.
//   2. naga emits WGSL, Vulkan SPIR-V (.spv), GLSL 330 core, and GLSL ES 3.00, plus reflected
//      GLSL UBO block names so `gl_backend.rs` binds them by name without hard-coding naga
//      mangling.
//   3. `cbindgen` regenerates `include/particles.h` when the `ffi` feature is enabled.

use std::env;
use std::fs;
use std::path::{Path, PathBuf};

use naga::back::{glsl, spv, wgsl};
use naga::front::wgsl as wgsl_in;
use naga::valid::{Capabilities, ModuleInfo, ValidationFlags, Validator};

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

fn write_spirv(
    module: &naga::Module,
    info: &ModuleInfo,
    stage: naga::ShaderStage,
    entry: &str,
) -> Vec<u8> {
    let opts = spv::Options {
        lang_version: (1, 3),
        flags: spv::WriterFlags::ADJUST_COORDINATE_SPACE,
        ..Default::default()
    };
    let pipeline = spv::PipelineOptions {
        shader_stage: stage,
        entry_point: entry.to_string(),
    };
    let words = spv::write_vec(module, info, &opts, Some(&pipeline))
        .unwrap_or_else(|e| panic!("SPIR-V emit failed for {entry}: {e:?}"));
    let mut bytes = Vec::with_capacity(words.len() * 4);
    for w in words {
        bytes.extend_from_slice(&w.to_le_bytes());
    }
    bytes
}

fn compile_shader(name: &str, src: &str, out_dir: &Path) -> Vec<String> {
    let (module, info) = parse_and_validate(name, src);

    let wgsl_out = wgsl::write_string(&module, &info, wgsl::WriterFlags::empty())
        .unwrap_or_else(|e| panic!("WGSL emit failed for {name}: {e:?}"));
    fs::write(out_dir.join(format!("{name}.wgsl")), wgsl_out).unwrap();

    // Vulkan-ready SPIR-V binaries validated on every build.
    for (ext, stage, entry) in [
        ("vert.spv", naga::ShaderStage::Vertex, "vs_main"),
        ("frag.spv", naga::ShaderStage::Fragment, "fs_main"),
    ] {
        let spv_bytes = write_spirv(&module, &info, stage, entry);
        fs::write(out_dir.join(format!("{name}.{ext}")), spv_bytes).unwrap();
    }

    let mut ubo_blocks = Vec::new();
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
        let mut blocks: Vec<String> = Vec::new();
        for (ext, stage, entry) in [
            ("vert", naga::ShaderStage::Vertex, "vs_main"),
            ("frag", naga::ShaderStage::Fragment, "fs_main"),
        ] {
            let (glsl_src, r) = write_glsl(&module, &info, version, stage, entry);
            blocks.extend(r.uniforms.values().cloned());
            fs::write(out_dir.join(format!("{name}.{suffix}.{ext}")), glsl_src).unwrap();
        }
        blocks.sort();
        blocks.dedup();
        if suffix == "glsl330" {
            ubo_blocks = blocks;
        } else {
            assert_eq!(
                ubo_blocks, blocks,
                "{name}: GLSL 330 and GLES 300 uniform block names differ"
            );
        }
    }
    ubo_blocks
}

fn write_if_changed(path: &Path, content: &str) {
    if let Ok(existing) = fs::read_to_string(path)
        && existing == content
    {
        return;
    }
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent).unwrap();
    }
    fs::write(path, content).unwrap();
}

fn main() {
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let shader_dir = manifest_dir.join("shaders");
    let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());

    println!("cargo:rerun-if-changed=build.rs");
    println!("cargo:rerun-if-changed=cbindgen.toml");
    println!("cargo:rerun-if-changed=shaders/flakes.wgsl");
    println!("cargo:rerun-if-changed=shaders/snowcap.wgsl");
    println!("cargo:rerun-if-changed=shaders/highlight.wgsl");

    let mut reflection = String::from("// Generated by build.rs from naga's GLSL reflection.\n");
    for (name, const_prefix) in [
        ("flakes", "FLAKES"),
        ("snowcap", "SNOWCAP"),
        ("highlight", "HIGHLIGHT"),
    ] {
        let src = fs::read_to_string(shader_dir.join(format!("{name}.wgsl")))
            .unwrap_or_else(|e| panic!("reading {name}.wgsl: {e}"));
        let blocks = compile_shader(name, &src, &out_dir);
        reflection.push_str(&format!(
            "pub const {const_prefix}_UBO_BLOCKS: &[&str] = &{blocks:?};\n"
        ));
    }
    fs::write(out_dir.join("gl_reflection.rs"), reflection).unwrap();

    if env::var("CARGO_FEATURE_FFI").is_ok() {
        println!("cargo:rerun-if-changed=src/ffi.rs");
        println!("cargo:rerun-if-changed=src/core.rs");
        let cfg = cbindgen::Config::from_file(manifest_dir.join("cbindgen.toml"))
            .expect("reading cbindgen.toml");
        let mut buf = Vec::new();
        cbindgen::Builder::new()
            .with_crate(&manifest_dir)
            .with_config(cfg)
            .generate()
            .expect("cbindgen failed")
            .write(&mut buf);
        let header = String::from_utf8(buf).expect("non-UTF8 header");
        write_if_changed(&manifest_dir.join("include/particles.h"), &header);
    }
}
