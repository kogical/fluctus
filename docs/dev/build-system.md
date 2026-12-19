# Build system, CI and adding a component

Verified: 2026-12-19 · Covers: `CMakeLists.txt`, `CMakePresets.json`, `cmake`, `Cargo.toml`, `justfile`, `scripts/just`, `scripts/ts/src/lib/components.ts`, `.github/workflows/ci.yml`

How the one CMake tree, the one Cargo workspace and the justfiles fit together.

## One cache for everything

- **C++.** The root `CMakeLists.txt` is a single superbuild. `build/<preset>/` holds every component, so Qt, KDE Frameworks and the shared libraries are found and built once. `cmake/FluctusSettings.cmake` sets C++23, the warning set (`fluctus_warnings`), sanitizers, and picks up `sccache`/`ccache` and `mold`/`lld` when present.
- **Rust.** The root `Cargo.toml` is a workspace over `crates/*` with one `Cargo.lock` and one `target/`, shared by `cargo`, CI and the CMake builds that link the crates.
- **`release-ffi` profile.** The release profile aborts on panic; `release-ffi` unwinds instead, so the FFI can turn a Rust panic into an error code rather than take KWin down. CMake links `target/release-ffi/libliquidglass.a`. Packagers can move `target/` with `-DFLUCTUS_CARGO_TARGET_DIR=…`.
- Each component installs under its own CMake install component (`dock`, `battery`, `media`, `updater`, `glass`), which is what lets `just dock install` touch only the dock's files.

## Justfile conventions

- Recipes only run a script: `{{ bun }} {{ ts }}/<area>/<script>.ts`, with both variables from `scripts/just/common.just`. The logic, and the list of components with their CMake targets and tests (`scripts/ts/src/lib/components.ts`), live in the scripts; see [scripts.md](scripts.md).
- Components share the verbs `build`, `test`, `test-san`, `install`, `uninstall`, `update`; the root verbs run them for every component.
- CTest tests carry their component as a label (`dock`, `battery`, `media`, `updater`, `glass`), and `just <component> test` runs only that label.

## CI

`.github/workflows/ci.yml` has two jobs: `scintilla` builds and tests the crate on Ubuntu with minimal and all features, and `ci` installs the toolchain and Bun on Arch Linux and runs `just ci` (Rust tests, C++ tests in Release and under ASan + UBSan, clang-tidy, clippy, and the scripts' format, lint, type and test checks). Run `just ci` locally before pushing.

## Adding a component

1. Create `extensions/<name>/` with a `CMakeLists.txt`. Link the shared targets (`fluctus_warnings`, `Fluctus::GlassClient`, …) and call `fluctus_allow_sanitizer_undefs()` on loadable plugins.
2. In the root `CMakeLists.txt`, add `option(FLUCTUS_BUILD_<NAME> …)` and an `add_subdirectory` with its own `CMAKE_INSTALL_DEFAULT_COMPONENT_NAME`.
3. Label its tests: `set_tests_properties(… PROPERTIES LABELS <name>)`.
4. Add it to `COMPONENTS` in `scripts/ts/src/lib/components.ts` (the root `install`, `uninstall` and `update` follow), then add `scripts/just/<name>.just` and `mod <name> 'scripts/just/<name>.just'` in the root justfile.
5. Write a user-facing `<name>/README.md`, and a `docs/<name>/` folder listed in `docs/README.md`.
6. A Rust crate goes in `crates/<name>/` and joins the workspace by itself.
