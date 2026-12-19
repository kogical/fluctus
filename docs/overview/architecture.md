# Architecture

Verified: 2026-12-19 · Covers: `CMakeLists.txt`, `Cargo.toml`, `extensions/dock/src`, `extensions/battery/src`, `extensions/media/src`, `extensions/updater/src`, `extensions/glass/src`, `libs`, `crates`

What each part of the monorepo is, how the parts talk to each other, and which license each one carries.

## The parts

| Path | What | License |
| --- | --- | --- |
| `extensions/dock/` | Fluctus Dock, Plasma applet `com.kogical.fluctus.dock`: a task manager with magnification | Apache-2.0 |
| `extensions/battery/` | Fluctus Battery, Plasma applet `com.kogical.fluctus.battery`: device batteries via `scintilla` | Apache-2.0 |
| `extensions/media/` | Fluctus Media, Plasma applet `com.kogical.fluctus.media`: now playing from MPRIS players, as a card, a list or a panel strip | Apache-2.0 |
| `extensions/updater/` | Fluctus Updater, Plasma applet `com.kogical.fluctus.updater`: pacman, paru and Flatpak updates with a mascot | Apache-2.0 |
| `extensions/glass/` | Fluctus Glass, KWin effect `fluctusglass` plus its settings module `kwin_fluctusglass_config` | GPL-3.0-or-later |
| `libs/glassclient/` | `Fluctus::GlassClient`, `Fluctus::GlassWidgets` and the `Kogical.FluctusGlass` QML module: the D-Bus client of the effect | Apache-2.0 |
| `libs/mpris/` | `Fluctus::Mpris`: MPRIS media players on the session bus as a Qt model, used by the dock and Fluctus Media; see [mpris/client.md](../mpris/client.md) | Apache-2.0 |
| `libs/liquidglass-qml/` | `Kogical.LiquidGlass`, a Qt Quick glass material that draws in the app itself | Apache-2.0 |
| `crates/liquidglass/` | Rust rendering engine the effect links (`gl` + `ffi` features) | Apache-2.0 |
| `crates/scintilla/` | Standalone async Rust crate for device discovery and battery reading (`ffi` feature for C/C++) | Apache-2.0 OR MIT |

All four applets are compiled `Plasma::Applet` plugins (`plasma_add_applet`) with a thin QML package. Each one keeps its logic in a headless `src/core/` that its tests use without Plasma, and its Plasma/KDE integration in `src/backend/`. The dock adds a Qt Quick layer, `src/quick/`, and stack persistence, `src/storage/`.

## How glass gets on screen

```text
app or applet ── GlassArea / GlassRequest ──D-Bus──▶ glass/src (KWin effect, GPL)
   (libs/glassclient)                                   │ picks windows, shapes, material
                                                        ▼
                                          crates/liquidglass (Rust, C ABI)
                                            renders into KWin's GL framebuffer
```

- Widgets ask for glass on parts of their own windows through `libs/glassclient`; the protocol is `libs/glassclient/include/FluctusGlass/GlassProtocol.hpp`, the only definition shared with the effect.
- The effect can also replace blur everywhere (global mode) without any client.
- `libs/liquidglass-qml` is a separate path: an app draws glass itself in Qt Quick, from the same optics source (`crates/liquidglass/shaders/optics.wgsl`, lowered to GLSL and committed).
- Without the effect, widgets fall back to a Frosted look; see [ui/glass-fallback.md](../ui/glass-fallback.md).

## How batteries get read

`extensions/battery/src/backend/ScintillaBridge` calls `scintilla`'s C ABI (`crates/scintilla/include/scintilla.h`) on a worker thread and gets a JSON snapshot back. All device I/O stays in the crate; see [scintilla/architecture.md](../scintilla/architecture.md).

## The license boundary

`extensions/glass/` links KWin, so it is GPL. Nothing in `libs/` or `crates/` may link GPL code: they must stay usable by any app, and reach the effect over D-Bus only. Every source file carries SPDX headers matching its folder.

## Where to go next

- Per-part detail: [dock/architecture.md](../dock/architecture.md), [glass/effect.md](../glass/effect.md), [battery/architecture.md](../battery/architecture.md), [media/architecture.md](../media/architecture.md), [updater/architecture.md](../updater/architecture.md), [liquidglass/engine.md](../liquidglass/engine.md).
- Why things are this way: [decisions.md](decisions.md).
