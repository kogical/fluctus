# Fluctus Particles

Verified: 2026-12-29 · Covers: `crates/particles`, `libs/particlesprotocol`, `extensions/particles`, `scripts/just/particles.just`, `scripts/ts/src/particles`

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

- `crates/particles` (Apache-2.0) owns physics, ledge occlusion, snow heightfields, click-to-ignore hit-testing and GPU rendering. Shaders are written once in WGSL (`shaders/*.wgsl`) and lowered by `naga` to SPIR-V, GLSL 330 and GLSL ES 3.00.
- `libs/particlesprotocol` (Apache-2.0) is the header-only D-Bus contract (`com.kogical.Fluctus.Particles1`) and the collider ID hash.
- `extensions/particles/effect` (GPL-3.0-or-later) is the KWin adapter plus its Desktop Effects page. It finds desktop plasmoids in `plasma-org.kde.plasma.desktop-appletsrc`, takes dock pill shapes from the blur region, and draws into KWin's bound FBO without copies.

## Engine

- `sim.rs` runs on a fixed tick, so behaviour is the same at any refresh rate and with any number of monitors. Between ticks the flake shader moves instances along their velocity by the lag in `mask_meta.y`; a flake must therefore be moved by its old velocity before that velocity is updated, or it visibly jumps on every tick.
- `surface.rs` treats snow as granular: slopes slide only past a threshold, displaced snow becomes clumps that land again, and carrying capacity follows a random profile that wanders over minutes. Don't add a smoothing pass or a fixed height profile: either one makes every drift converge on the same smooth curve.
- Resizing never moves snow on screen: cells sit on a grid (`origin`, `first_cell`) that is independent of the ledge's edges. Don't resample on resize; a dock grows on both sides at every hover and the snow visibly stretches.
- `heave()` knocks snow off a panel that grows under the pointer (a magnifying dock). Nothing lands on it until the pointer leaves; otherwise the same lumps are kicked over and over. Panels that keep their size keep their snow.
- Snow that loses its ledge moves to `falling`: it drops at once and crumbles on the way into lumps, extra flakes and dust. It must never hover. Loose snow falls only a little faster than flakes; anything heavier reads as a line dropping.
- Desktop widgets are `slippery` (`slide_off_widgets`, on by default): snow creeps outward and pours off the sides, as a crumb now and then. Keep it subtle: `flush_spill` caps the rate. Ignored elements hold no snow at all; flakes fall behind them.
- 30% of the flakes (`PASS_BEHIND`) fall behind windows, panels and widgets, which is what shows through glass. Fluctus widgets blur the wallpaper inside Plasma and never see the snow, so `flakes.wgsl` draws flakes behind a `glass` card blurred, on top of the card.
- `air.rs` is a small fluid grid stirred by the cursor. Only the moving region is simulated.
- Cursor brushing depends on distance swept, never on time, so a resting pointer does nothing.
- `frozen` rects in `FpFrameInput` are outputs nobody can see. Snow there is kept as it is, including that of the window that went fullscreen.

## KWin side

- `isActive()` must not depend on the paused state. KWin leaves inactive effects out of the paint chain, and `prePaintScreen` is the only place that notices a pause has ended.
- An output is covered when its topmost regular window is fullscreen or is a borderless, unmaximized window of the monitor's size (how many games do it). A covered output gets no drawing and no repaints, and direct scanout stays possible there.
- Each output repaints only what `updateDamage()` returns: the desktop not hidden behind opaque windows, plus visible snowcaps. Everything drawn must be clipped to the region KWin repaints (`FpRenderTarget::clip`), or snow blends twice onto old pixels.
- KWin skips windows outside the repainted region, but a snowcap reaches above its window. `drawCapsBelow()` draws those in the right order.
- A panel's snow ledge is its blur region. A panel without one, such as Fluctus Dock when no blur or glass effect runs, falls back to its whole surface, including empty headroom.
- Plasma's `ItemGeometries` are relative to the desktop containment, so `parsePlasmaAppletsConfig` adds the current work-area origin. A monitor returning maps its panel after the config was first parsed, and that changes the work area without touching the config file; the effect re-parses when an output's work area changes so snow stays on the widgets.
- A spectacle screenshot re-renders the whole scene, so it can't show partial-repaint bugs. To see them, run the nested KWin windowed inside another one and capture the outer one.
- `qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.debug fluctusparticles <arg>`: `stats`, `outputs` (coverage and repainted share per monitor), `panels` (frame, blur region and snow ledge of each panel), `pointer X Y`, `clear`, or an empty string for the pause state.

## Commands

- `just particles build` / `just particles test` / `just particles test-san`
- `just particles header` — regenerate `crates/particles/include/particles.h` after editing `crates/particles/src/ffi.rs` or `core.rs`.
- `cargo run --release -p particles --example cost` — CPU cost of the simulation when calm, plowing and dragging.
- `just particles nested --windowed` — run the fresh build in an isolated nested KWin without touching the live session.
- `just particles install` then `just particles enable` — install and enable; like Fluctus Glass, new KWin effect code runs only after logging out and in.
