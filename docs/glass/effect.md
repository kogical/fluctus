# The Fluctus Glass effect

Verified: 2026-12-19 · Covers: `extensions/glass/src`, `extensions/glass/kcm`, `extensions/glass/tests`, `scripts/ts/src/glass`, `scripts/just/glass.just`, `libs/glassclient`

How the KWin effect decides what gets glass, how clients talk to it, and how to test it without breaking your session.

## Where things live

| File | Role |
| --- | --- |
| `extensions/glass/src/glasseffect.*` | The KWin adapter: global mode, per-window state, backdrop capture, the Dual Kawase blur chain (after KWin's own Blur), repaint tracking and the call into `crates/liquidglass`. |
| `extensions/glass/src/glassservice.*` | The D-Bus service `com.kogical.Fluctus.Glass`, interface `com.kogical.Fluctus.Glass1`, owned by KWin while the effect is loaded. |
| `extensions/glass/src/binding.*` | Picks the window a request belongs to, and tells a duplicate request from a separate piece of glass. Pure Qt, unit-tested. |
| `extensions/glass/src/shapes.*` | Turns a window's blur region into rounded glass shapes. Pure Qt, unit-tested. |
| `extensions/glass/src/material.*` | Parses a material (glass, plain blur or none) from the D-Bus parameters or the global settings. Pure Qt, unit-tested. |
| `extensions/glass/src/fluctusglass.kcfg` | The effect's settings; `extensions/glass/kcm/` is its page in Desktop Effects. |
| `extensions/glass/src/shaders/` | KWin-side GLSL for the blur chain and plain blur; the glass itself is drawn by the Rust engine. |
| `libs/glassclient/` | The client side: `GlassRequest` (C++), `GlassArea` and `GlassSettingsDialog` (QML), the same dialog and `GlassMaterialWidget` for Qt Widgets apps (`Fluctus::GlassWidgets`), `GlassProfile`; the protocol is `include/FluctusGlass/GlassProtocol.hpp`. |

## Two ways to get glass

- **On request.** A client registers, attaches to one of its own windows and sends shapes and parameters. The effect accepts a request only for windows whose process id matches the caller's. `GlassRequest::setRegion` also sets the matching KWin blur region, which gives the glass its shape and is what users without the effect see.
- **Which window.** A client can't name its window to KWin, so the effect scores the process's windows by size, type and title (`scoreCandidate`). Identical windows, like the same dock on two monitors, tie: clients that know their position send it (`GlassRequest::setMatchPosition`), and a request moves off a window where another one already draws the same glass. If two still share a window, only the newest is drawn.
- **Global mode.** Glass replaces blur for chosen categories (windows, decorations, menus and popups, panels, notifications), with window-class lists to force or exclude apps. In global mode the effect advertises Wayland blur support itself, so the stock Blur effect can be turned off; windows global mode skips then get no blur.
- A client can opt out even in global mode: mode `plain` asks for frosted blur, `none` for no backdrop effect.

## Repaint cost

- The backdrop capture is kept between frames and reallocated only when the area the shaders need leaves it.
- Refraction samples a margin beyond the glass, so the glass repaints when something changes in that margin outside its own window (`margin` repaints). Damage elsewhere in an overlapping window doesn't count.
- `qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.debug fluctusglass stats` prints frames, glass passes and repaints by cause since the last call. The same `debug` hook takes `pointer X Y` to drive the pointer state in tests.
- Measured cost: [performance.md](performance.md).

## Testing

- `just glass test` builds `test_glass_logic` (shapes, materials, service; CTest label `glass`). It needs KWin's development files to configure.
- `just glass nested` runs the fresh build in an isolated nested KWin with its own D-Bus session and config (`scripts/ts/src/glass/nested.ts`; `just glass nested --help` lists its options). This is the only way to see a new build without logging out.
- `just glass parity` scores renders against Apple reference images with `scripts/ts/src/glass/parity/`. The images aren't redistributable: put them in `$FLUCTUS_PARITY_REFS` (default `~/.cache/fluctus/parity-refs`).
- `just glass bench` A/B-measures the effect loaded in your session against stock blur (`scripts/ts/src/glass/bench/`).
- Demos for clients are in `libs/glassclient/examples/`; `DEMO_QML=libs/glassclient/examples/TwinPills.qml just glass nested` checks that two identical windows each get their own glass.

## Gotchas

- KWin never unloads a plugin. After `just glass update`, `just glass reload` only restarts the effect object; the code is still the build loaded at login.
- The effect is built against KWin's private headers; after a KWin upgrade, rebuild it or it won't load (`just doctor` notices).
- The engine is linked from `target/release-ffi/`, where a Rust panic becomes an error code instead of killing KWin.
