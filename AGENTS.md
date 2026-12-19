# AGENTS.md

Fluctus is a monorepo of KDE Plasma 6.8+ extensions: a dock, a battery widget and an update widget (Plasma applets), a KWin Liquid Glass effect, and the Apache-2.0 libraries and Rust crates behind them.

- Keep this file minimal: only what nearly every agent working here needs. All technical detail goes in `docs/` (start at `docs/README.md`).
- When you touch `docs/`, follow `docs/WRITING.md` (the `docs-upkeep` skill does this). When you change documented behaviour, update or delete the doc in the same commit.
- `README.md` files are user-facing; follow `docs/dev/readme.md` and load the `copywriting` skill before changing their wording.
- Before finishing: `just fmt && just test`, plus `just test-san` after touching `extensions/dock/src/core/`, `extensions/dock/src/quick/`, `extensions/glass/src/` or `libs/`. CI runs `just ci` (lints, tests, sanitizers).

## Hard rules

- Install only through the justfiles (`just install`, `just <component> update`). They unlink the old files first; overwriting a plugin that plasmashell or KWin has mapped can crash the session.
- KWin never unloads an effect. New `extensions/glass/` or `crates/liquidglass/` code runs only after logging out and in, or in `just glass nested`. Never report a live result for a new effect build without that.
- Nothing in `libs/` or `crates/` may link GPL code. They reach the effect over D-Bus; `libs/glassclient/include/FluctusGlass/GlassProtocol.hpp` is the only shared definition.
- Fluctus Dock has animation invariants (no geometry bindings in `TaskDelegate.qml`, no `Repeater`, no per-frame `setSize()`, GUI-thread animation only, no clobbering Plasma's panel blur). Read `docs/dock/architecture.md` before touching `extensions/dock/`.
- scintilla's vendor drivers write to real devices: read-only requests, narrow matching. Read `docs/scintilla/vendors.md` before touching `crates/scintilla/src/vendors/`.
- Every source file starts with SPDX headers: Apache-2.0, GPL-3.0-or-later under `extensions/glass/`, Apache-2.0 OR MIT under `crates/scintilla/`.
- Scripts are TypeScript under `scripts/ts/src`, run by Bun; justfile recipes only call them. The only shell script is `scripts/bash/setup.sh`, and there is no Python. Follow the `kogical-structure` and `kogical-typescript` skills; see `docs/dev/scripts.md`.
- Generated files stay in step: `just liquidglass header` after changing `crates/liquidglass/src/ffi.rs`, `just liquidglass qt-core` after changing `crates/liquidglass/shaders/optics.wgsl`; `crates/scintilla/include/scintilla.h` is edited by hand with `src/ffi.rs`.

## Humans in the loop

Some steps need a person (waking a device, plugging hardware in, a password), and nobody may be watching. Do everything else first, then ask for all such steps at once with exact instructions and a time window. Unless the person says they are steering live, don't block on them. A step that needed a person and didn't happen is reported as not done.
