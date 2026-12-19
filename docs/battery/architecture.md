# Battery widget architecture

Verified: 2026-12-19 · Covers: `extensions/battery/src`, `extensions/battery/package`, `extensions/battery/CMakeLists.txt`, `extensions/battery/tests`, `scripts/ts/src/demo/battery.ts`

How Fluctus Battery gets device data from `scintilla` and turns it into a panel indicator and a popup.

## Layers

| Layer | Path | What it holds |
| --- | --- | --- |
| Core | `extensions/battery/src/core/` | Headless logic: `BatteryLogic` (headline percentage, charging state, severity, icon names, display text, which devices need permission) and `AdaptiveLayout` (picks a presentation from the container size, from a tiny panel bar to a wide desktop dashboard). Tested by `test_battery_core`. |
| Backend | `extensions/battery/src/backend/` | `BatteryApplet` (the `Plasma::Applet`: refresh timers, filters, glass state, the udev command), `BatteryDeviceModel` (the list model QML shows), `ScintillaBridge` (discovery on a worker thread). |
| QML | `extensions/battery/package/contents/ui/` | Compact (panel) and full (popup) views, the list and rings styles, presets, and the settings pages. |

## Data flow

- `ScintillaBridge` owns a `scintilla_client_new()` handle and runs `scintilla_client_discover_json()` on its own thread, so slow probes never block plasmashell. Requests that arrive while a pass is running coalesce into one; `scintilla_client_cancel()` stops a pass on shutdown.
- The JSON snapshot goes through `BatteryLogic` into `BatteryDeviceModel`. Enum names in that JSON are parsed by `BatteryLogic`; keep them in step with `crates/scintilla/src/ffi.rs`.
- `BatteryApplet` refreshes on a poll timer (30 s by default, the `pollIntervalSeconds` setting) and debounces bursts of refresh requests.
- The crate is built by CMake as a static library with its `ffi` feature (`target/release/libscintilla.a`) and declared in `crates/scintilla/include/scintilla.h`.

## Devices it can't read

- A device whose battery needs `/dev/hidraw*` access without permission is still listed, marked *Needs access*. Devices that are asleep or need permission stay visible even when devices without battery data are hidden.
- `just battery install` installs `crates/scintilla/udev/70-scintilla.rules` into `lib/udev/rules.d`. udev only reads `/usr/lib` and `/etc`, so with another prefix the rule is ignored.
- The Devices settings page offers `BatteryApplet::udevRuleCommand()`, from `scintilla_udev_install_command()`, which merges rules into `/etc/udev/rules.d/71-scintilla-local.rules` without replacing the packaged file. See [scintilla/permissions.md](../scintilla/permissions.md).

## Headline percentage

For a device with several cells, the headline is the primary cell, or the lowest active wearable cell (left or right earbud), so a nearly empty bud isn't hidden behind a full case. Devices that only report coarse levels (`CoarseLevel`) map to approximate percentages for colour and sorting.

## Glass

Glass surfaces and glass settings load through a `Loader` (`WidgetSurface.qml` → `GlassSurface.qml`, `ConfigAppearance.qml` → `GlassProfileSettings.qml`) and fall back to `FrostedSurface.qml`; see [ui/glass-fallback.md](../ui/glass-fallback.md). `BatteryApplet` watches the effect's D-Bus name to know when glass appears or goes away.

## Demo mode

- For recording README clips with a device you don't own. Started with `FLUCTUS_BATTERY_DEMO=<file>` in plasmashell's environment, `BatteryApplet` watches that file: while it exists, its JSON (the same shape as `scintilla_client_discover_json()`) replaces discovery, re-read on every change; once it is removed, discovery resumes.
- Without the variable nothing is watched. `just battery demo start` sets it for one plasmashell restart, and `scripts/ts/src/demo/battery.ts` writes the scene at 30 frames a second so the ring rises smoothly.

## Commands

`just battery build`, `test`, `test-san`, `install`, `update`, `preview` (the installed widget in `plasmawindowed`), and `demo` (see above).
