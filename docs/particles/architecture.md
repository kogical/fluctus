# Fluctus Particles

Verified: 2026-12-20 · Covers: `crates/particles`, `libs/particlesprotocol`, `extensions/particles`, `scripts/just/particles.just`, `scripts/ts/src/particles`

Interactive desktop particles (starting with Snow) that collide and accumulate on windows, panels, docks and desktop plasmoids.

## Architecture & license boundary

```text
System Settings (Desktop Effects KCM) / D-Bus clients
  ParticlesProtocol.hpp ── D-Bus ──▶ KWin effect stub (GPL-3.0-or-later)
                                       │ windows, panels, outputOrder plasmoids, picker
                                       ▼
                                crates/particles (Apache-2.0 Rust, C ABI)
                                  zero-copy GL renderer + Vulkan SPIR-V shaders
```

- **`crates/particles` (Apache-2.0):** Owns all physics, occlusion-aware top-edge ledge extraction, curved rounded-corner 1D accumulation heightfields (`{ snow, water }` cells ready for future melting/rain), swept-cursor air wake & snow plowing, click-to-ignore hit-testing, and GPU rendering. Shaders are authored once in WGSL (`shaders/*.wgsl`) and lowered by `naga` to **Vulkan SPIR-V**, WGSL, GLSL 330 core and GLSL ES 3.00. Desktop snow uses a zero-copy rounded-rect SDF cutout in `flakes.wgsl` so falling flakes pass cleanly behind desktop widget cards while snowcaps sit on top of their borders.
- **`libs/particlesprotocol` (Apache-2.0):** Header-only D-Bus contract (`com.kogical.Fluctus.Particles1`) and deterministic 64-bit collider ID hash.
- **`extensions/particles/effect` (GPL-3.0-or-later):** Thin KWin 6.8 adapter (`fluctusparticles`) plus its Desktop Effects settings page (`kwin_fluctusparticles_config`). Automatically discovers desktop plasmoids from `plasma-org.kde.plasma.desktop-appletsrc` using `Workspace::outputOrder()` and `MaximizeArea`, infers dock pill corner radii from `surface->blurRegion()`, skips top-edge panels as snow catchers, excludes screenshot overlays from fullscreen pause, and draws directly into KWin's active FBO with zero framebuffer copies.

## Commands

- `just particles build` / `just particles test` / `just particles test-san`
- `just particles header` — regenerate `crates/particles/include/particles.h` after editing `crates/particles/src/ffi.rs` or `core.rs`.
- `just particles nested --windowed` — run the fresh build in an isolated nested KWin without touching the live session.
- `just particles install` then `just particles enable` — install and enable; like Fluctus Glass, new KWin effect code runs only after logging out and in.
