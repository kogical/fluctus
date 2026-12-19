# Build system, CI and adding a component

Verified: 2026-12-19 · Covers: `CMakeLists.txt`, `CMakePresets.json`, `cmake`, `Cargo.toml`, `justfile`, `scripts/just`, `scripts/ts/src/lib/components.ts`, `.github/workflows/ci.yml`, `.github/pull_request_template.md`

How the one CMake tree, the one Cargo workspace and the justfiles fit together.

## One cache for everything

- **C++.** The root `CMakeLists.txt` is a single superbuild. `build/<preset>/` holds every component, so Qt, KDE Frameworks and the shared libraries are found and built once. `cmake/FluctusSettings.cmake` sets C++23, the warning set (`fluctus_warnings`), sanitizers, and picks up `sccache`/`ccache` and `mold`/`lld` when present.
- **Rust.** The root `Cargo.toml` is a workspace over `crates/*` with one `Cargo.lock` and one `target/`, shared by `cargo`, CI and the CMake builds that link the crates.
- **`release-ffi` profile.** The release profile aborts on panic; `release-ffi` unwinds instead, so the FFI can turn a Rust panic into an error code rather than take KWin down. CMake links `target/release-ffi/libliquidglass.a`. Packagers can move `target/` with `-DFLUCTUS_CARGO_TARGET_DIR=…`.
- Each component installs under its own CMake install component (`dock`, `battery`, `media`, `updater`, `glass`), which is what lets `just dock install` touch only the dock's files.

## Justfile conventions

- The root `justfile` holds settings, `import`s of the topic files in `scripts/just/` (`build`, `install`, `release`, `docs`, `scripts`) and a `mod` per component and crate, so component recipes run as `just dock test`.
- Every recipe has a comment and a `[group(…)]`, runs from the repository root (modules set `working-directory`), and is one call: `bun scripts/ts/src/<area>/<script>.ts`. The logic, and the list of components with their CMake targets and tests (`scripts/ts/src/lib/components.ts`), live in the scripts; see [scripts.md](scripts.md).
- The entry points are `fmt`, `lint` (formatting, lints and types; warnings are errors), `test` and `ci` (`lint`, `test`, `test-san`).
- Components share the verbs `build`, `test`, `test-san`, `install`, `uninstall`, `update`; the root verbs run them for every component.
- CTest tests carry their component as a label (`dock`, `battery`, `media`, `updater`, `glass`), and `just <component> test` runs only that label.

## CI

`.github/workflows/ci.yml` installs the libraries from pacman on Arch Linux, Rust from `rust-toolchain.toml` through rustup, a pinned `just` and Bun, then runs `just ci` as two parallel jobs: `just lint test` (the scripts' checks, `docs-check`, `compat/plasma.json`, rustfmt, clang-tidy, clippy, Rust tests, C++ tests in Release) and `just test-san` (the C++ tests under ASan + UBSan). Run `just fmt && just ci` locally before pushing; the pull request template asks for it.

Only pushes to `main` save caches (ccache and `Swatinem/rust-cache` per job, pacman once); pull requests restore `main`'s. Actions are pinned by commit SHA; `.github/dependabot.yml` bumps them, the Rust toolchain, Cargo and the scripts' packages in one weekly pull request. A cache a pull request saved would be visible to that pull request only and would push `main`'s out of the 10 GB quota. The CMake trees aren't cached: a fresh checkout makes every source newer than its object file, so ccache does the work instead.

## Adding a component

1. Create `extensions/<name>/` with a `CMakeLists.txt`. Link the shared targets (`fluctus_warnings`, `Fluctus::GlassClient`, …) and call `fluctus_allow_sanitizer_undefs()` on loadable plugins.
2. In the root `CMakeLists.txt`, add `option(FLUCTUS_BUILD_<NAME> …)` and an `add_subdirectory` with its own `CMAKE_INSTALL_DEFAULT_COMPONENT_NAME`.
3. Label its tests: `set_tests_properties(… PROPERTIES LABELS <name>)`.
4. Add it to `COMPONENTS` in `scripts/ts/src/lib/components.ts` (the root `install`, `uninstall` and `update` follow), then copy `scripts/just/media.just` to `scripts/just/<name>.just` and add `mod <name> 'scripts/just/<name>.just'` to the root justfile.
5. Write a user-facing `<name>/README.md`, and a `docs/<name>/` folder listed in `docs/README.md`.
6. A Rust crate goes in `crates/<name>/` and joins the workspace by itself.
