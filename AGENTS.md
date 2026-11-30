# AGENTS.md — Fluctus Developer & Agent Guidelines

The architectural invariants, coding standards and workflow rules for contributing to
**Fluctus**, a monorepo of KDE Plasma extensions. Repository layout, shared caches and
justfile conventions: [docs/development.md](docs/development.md).

---

## 1. Architecture Overview

| Path | What | License |
| --- | --- | --- |
| `dock/` | Fluctus Dock, Plasma 6.8+ applet `com.kogical.fluctus.dock` | Apache-2.0 |
| `battery/` | Fluctus Battery, Plasma 6.8+ applet `com.kogical.fluctus.battery` (C++ on the `scintilla` C ABI) | Apache-2.0 |
| `glass/` | Fluctus Glass, KWin effect `fluctusglass` | GPL-3.0-or-later |
| `libs/glassclient/` | `Fluctus::GlassClient` + `Kogical.FluctusGlass` QML module (D-Bus client of the effect) | Apache-2.0 |
| `libs/liquidglass/` | `Kogical.LiquidGlass` Qt Quick material | Apache-2.0 |
| `crates/liquidglass/` | Rust rendering engine linked by the effect (`gl` + `ffi` features) | Apache-2.0 |
| `crates/scintilla/` | Standalone async Rust crate for device discovery and battery reading (`ffi` feature for C/C++ hosts) | Apache-2.0 OR MIT |

Fluctus Dock is a compiled `Plasma::Applet` with a strict three-layer separation (paths under `dock/`):

- **`src/core/` (`fluctus_core`)** — Pure C++23 physics, math, and layout engine. **Zero QtQuick or KDE dependencies.** Must remain headless-testable via `test_dock_physics`.
- **`src/quick/` (`DockLayoutItem`, `DockAnimationDriver`, `BlurRegionController`, `DockIconItem`)** — Qt Quick integration layer bridging `fluctus_core` to `QQuickItem`, `QAbstractItemModel`, and `KWindowEffects`.
- **`src/backend/` (`FluctusApplet`, `SmartLauncherBackend`, `TaskBackend`, `ShortcutManager`)** — Plasma/KF6 system integration (D-Bus SmartLauncher singleton, KService Jump Lists, global shortcut routing).
- **`package/contents/`** — Thin declarative QML shell (`main.qml`, `TaskDelegate.qml`, `TaskContextMenu.qml`, `ToolTipDelegate.qml`, `GroupDialog.qml`, `TaskGroupWindows.qml`, Kirigami `Config*.qml`, and KConfigXT `main.xml`).

Fluctus Glass is a thin KWin adapter (`glass/src/`): window/shape selection, global mode and the D-Bus service; all rendering goes through `crates/liquidglass`.

Fluctus Battery keeps all device I/O in `crates/scintilla`: `battery/src/backend/ScintillaBridge` runs discovery on a worker thread through the C ABI, and `battery/src/core/` holds headless-testable filtering and layout logic. scintilla's vendor drivers write to real devices, so they must match narrowly (product IDs plus a vendor-defined HID collection) and stay read-only; see [crates/scintilla/docs/adding-vendors.md](crates/scintilla/docs/adding-vendors.md).

---

## 2. Hard Invariants (Do Not Break)

1. **Never bind `x`, `y`, `width`, `height`, or `scale` in `TaskDelegate.qml`.**
   - `DockLayoutItem` owns delegate lifecycle and drives `setPosition()` + `setScale()` directly from C++.
   - Never replace `DockLayoutItem`'s C++ delegate management with a QML `Repeater` (breaks ghost-slot removal animations and `rowsMoved` ordering).
2. **Never call `setSize()` per animation frame.**
   - Delegates have a fixed logical size (`effectiveDelegateLogicalSize`, updated only on config or container resize). Per-frame updates must only call `setPosition()`, `setScale()`, and `setOpacity()`.
3. **Animate strictly on the GUI thread.**
   - `DockAnimationDriver` (`QAbstractAnimation`) runs on the GUI thread and stops immediately when `DockPhysicsEngine::isSettled()` returns `true` (0% idle CPU). Never mutate `QQuickItem` from `QQuickWindow::beforeSynchronizing` (render thread).
4. **Never clobber Plasma's panel blur/contrast when disabled.**
   - `BlurRegionController` tracks `m_appliedBlur` and `m_appliedContrast` and only calls `KWindowEffects::enableBlurBehind(..., false)` / `enableBackgroundContrast(..., false)` when Fluctus itself previously enabled them.
   - In **Default (Panel / Panel Colorizer)** mode (`backgroundMode === 0`), `blurEnabled` must stay `false` so Plasma's `PanelView` and Panel Colorizer keep full control over the panel window.
5. **Structural-only implicit sizing.**
   - Update `implicitWidth`/`implicitHeight` only on model count, config, or container geometry changes — never on hover animation frames (prevents Wayland panel surface resize storms).
6. **Always use resting coordinates for drag-and-drop insertion indices.**
   - Call `DockLayoutItem::restingInsertionIndex(x, y)` so reordering under magnification never thrashes between adjacent slots.
7. **Never keep a `QModelIndex` of TasksModel across model changes in QML.**
   - Rebuild it from the row (`tasksModel.makeModelIndex(row[, child])`) when you use it. Read a group's windows through `TaskGroupWindows.qml`, never a `DelegateModel` rooted at a stored index (it goes stale when TasksModel regroups).
8. **Never link GPL code from `libs/` or `crates/`.**
   - They must stay usable by any app; they talk to the effect over D-Bus (`GlassProtocol.hpp` is the only shared definition).
9. **Never overwrite an installed plugin in place.**
   - plasmashell and KWin keep plugins memory-mapped. Install through the justfiles, which unlink the previous files first.
   - KWin never unloads a plugin: after `just glass update` the running session still executes the effect code it loaded at login. Changed effect or `crates/liquidglass` code runs only after logging out and back in (or in `just glass nested`). Never report a live result for a new effect build without that.

---

## 3. C++23 & QML Coding Standards

- **C++23** (`CMAKE_CXX_STANDARD 23`, no GNU extensions).
- All targets build cleanly with `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor`.
- **Memory safety**:
  - Use `std::unique_ptr` for non-`QObject` heap allocations; no raw `new`/`delete`.
  - Use `QPointer<T>` for all non-owning `QObject`/`QQuickItem`/`QWindow` observers and null-check before dereference.
  - Mark pure math helpers `constexpr` and `[[nodiscard]]`.
- **QML**:
  - Use KDE Plasma 6 / Qt 6 unversioned imports (`import QtQuick`, `import org.kde.kirigami as Kirigami`, `import org.kde.plasma.plasmoid`).
  - Prefer native KDE Plasma components (`PlasmaExtras.Menu` for context menus, `PlasmaCore.ToolTipArea` for tooltips, `Kirigami.FormLayout` + `Kirigami.Separator { Kirigami.FormData.isSection: true }` for config pages).
  - Never commit hardcoded absolute paths or system-specific hacks.
- **Rust**: edition 2024 in the root Cargo workspace; keep `just liquidglass lint` and `just scintilla lint` (clippy) clean and the C ABI in `include/liquidglass.h` regenerated (`just liquidglass header`) whenever `ffi.rs` changes. The glass optics are written once, in `crates/liquidglass/shaders/optics.wgsl`; after changing it, run `just liquidglass qt-core` to regenerate the committed `libs/liquidglass/shaders/liquidglass_core.glsl` (`cargo test` fails while it is stale). `crates/scintilla/include/scintilla.h` is written by hand: update it with `src/ffi.rs`.
- **Every source file** starts with SPDX headers (`SPDX-FileCopyrightText` + `SPDX-License-Identifier`): Apache-2.0, GPL-3.0-or-later under `glass/`, or Apache-2.0 OR MIT under `crates/scintilla/`.

---

## 4. Adding New QML Files or Config Keys

Whenever you add a new QML file under `dock/package/contents/`:
1. Add it to `FLUCTUS_QML_SOURCES` in [dock/CMakeLists.txt](dock/CMakeLists.txt). Every file in that list gets its `QT_RESOURCE_ALIAS` automatically, so `plasma_add_applet` embeds it cleanly.

Whenever you add a new configuration setting:
1. Declare the `<entry>` with a sensible `<default>` in [dock/package/contents/config/main.xml](dock/package/contents/config/main.xml).
2. Expose `cfg_<name>` in the appropriate `Config*.qml` page (`ConfigAppearance.qml`, `ConfigPhysics.qml`, or `ConfigBehavior.qml`).
3. Bind `Plasmoid.configuration.<name>` in `main.qml`.

---

## 5. Build, Test & Verification Commands

Run from the repository root (`just` lists everything; `cd dock && just test` works too).

- **Fast dock build**: `just dock build` (only the applet target)
- **Everything, with all tests**: `just test` (Rust engine + every C++ test)
- **Sanitizer tests (ASan + UBSan)**: `just test-san`
- **Lint**: `just lint` (clang-tidy + clippy)
- **What CI runs**: `just ci`
- **Install / Update**: `just install` / `just update restart=no` (or per component: `just dock update`, `just glass update`)
- **Force CMake reconfigure** (after adding files or changing options): `just reconfigure`

Always run `just test` (and `just test-san` after modifying `dock/src/core/`, `dock/src/quick/`, `glass/src/` or `libs/`) before considering a change complete.

---

## 6. Working With a Human in the Loop

Some steps need a person: moving or waking a device, plugging hardware in, clicking through a vendor app, typing a password. Assume nobody is watching the session in real time.

- **Don't block on it.** When you hit such a step, say so in one line ("I'll ask you to wake the mouse later; for now I'm doing the settings pages") and carry on with work that doesn't need them.
- **Batch the asks.** Collect every human-only step and ask for them together, once you have nothing else left that can proceed without them. Give exact, short instructions and a time window ("move and click the mouse for ~30 seconds, starting now").
- **Unless they're steering live.** If the person says they're watching and want to do it now, do it now.
- **Never fake it.** A step that needed a human and didn't happen is reported as not done, with what to do next time.
