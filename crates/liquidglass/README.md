# liquidglass

The Rust engine that renders Liquid Glass for [Fluctus Glass](../../extensions/glass/README.md). It knows nothing about KWin or Qt: hand it a backdrop texture, a target and a description of the glass, and it draws.

- **One shader source.** The look is written once in WGSL (`shaders/optics.wgsl`). At build time `naga` turns it into GLSL 330 core and GLSL ES 3.00 for the OpenGL backend, and into the GLSL that the Qt Quick module in `libs/liquidglass-qml` commits.
- **Zero-copy OpenGL backend** (`gl` feature). It borrows the host's GL context, textures and framebuffer; the KWin effect uses it this way.
- **wgpu backend** (`wgpu` feature). Cross-platform rendering, used by the headless GPU tests.
- **C ABI** (`ffi` feature). An allocation-free API with a generated header, [include/liquidglass.h](include/liquidglass.h).
- **Core** (always on). SDF shapes, bezel and Kawase math, pointer physics and uniform packing, with no GPU dependency.

## Working on it

```bash
just liquidglass test       # core and shader codegen tests
just liquidglass test-gpu   # headless wgpu rendering tests (needs a GPU driver)
just liquidglass check      # the gl + ffi build the KWin effect links
just liquidglass header     # regenerate include/liquidglass.h
just liquidglass qt-core    # regenerate the Qt Quick GLSL after changing the optics
just liquidglass doc        # API docs
```

The crate belongs to the Cargo workspace at the repository root and shares its `target/` directory with every other build, including the one CMake runs for the effect. The parity test needs Apple's reference images, which can't be redistributed: put them in `$FLUCTUS_PARITY_REFS` (default `~/.cache/fluctus/parity-refs`), or the test skips itself.

How it fits together: [docs/liquidglass/engine.md](../../docs/liquidglass/engine.md) and [docs/glass/optics.md](../../docs/glass/optics.md).

Licensed under [Apache-2.0](LICENSE).
