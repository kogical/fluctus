# Decisions

Verified: 2026-12-17 · Covers: `extensions/dock/src`, `extensions/dock/package`, `extensions/glass/src`, `crates/scintilla/src/vendors`, `scripts/just/common.just`

Choices that look odd without their reason, and options already ruled out, so nobody repeats the dead end.

## Packaging and install

- **Compiled applets, not QML-only plasmoids.** Since Plasma 6.6 the task manager's private QML import is not public, so a third-party task manager must link `PW::LibTaskManager` and KF6 in C++. `plasma_add_applet` also embeds the QML in the plugin, so nothing lands in the global QML import path.
- **The dock's id changed** from `com.kogical.fluctus` to `com.kogical.fluctus.dock` with the monorepo. `just dock update` still removes the old applet and moves panels over (the `legacy_applet` lines in `scripts/just/dock.just`).
- **Reinstall by unlinking, never overwriting.** plasmashell and KWin keep plugins memory-mapped; overwriting one in place can crash the session. `scripts/just/common.just` records each install in a manifest and deletes those files first.
- **KWin never unloads an effect.** A reinstalled effect runs only after logging out and in, or in `just glass nested`.

## Dock

- **No `Repeater` for delegates.** `Repeater` destroys a delegate as soon as its row is removed (no removal animation) and its child order drifts after `rowsMoved`. `DockLayoutItem` creates delegates itself and keeps removed ones as ghost slots that animate out.
- **Scale, don't resize.** Resizing icons per frame re-rasterizes them; delegates keep a fixed size and only their scale and position animate.
- **Animate on the GUI thread.** `QQuickWindow::beforeSynchronizing` runs on the render thread in plasmashell's threaded loop, where touching `QQuickItem`s is unsafe. `DockAnimationDriver` is a `QAbstractAnimation` instead, stopped when the physics settle.
- **Layout in resting space.** Magnification maps resting positions through a closed-form integral, so the icon under the pointer never drifts; see [dock/physics.md](../dock/physics.md). Mapping the magnified row back to the pointer creates a feedback loop.
- **Reuse Plasma's shortcut names.** `ShortcutManager` registers the stock `activate task manager entry N` actions under `plasmashell`, so existing Meta+1…9 bindings carry over. A separate global-shortcut component still conflicts, since only one owner gets the key.
- **Never read `/dev/input`.** `FluctusApplet` learns that Meta is held from `KModifierKeyInfo`. Reading raw evdev, as an older Plasma dock did, works only for the `input` group and behaves like a keylogger.
- **Our own MPRIS client.** The dock read players through `org.kde.plasma.private.mpris`, a private Plasma import like the task manager one that broke in 6.6, and `libkmpris` installs no headers. `libs/mpris` talks to the players over D-Bus instead.
- **MPRIS types are registered per applet.** Each applet names `Fluctus::Mpris` in its own QML module with `QML_FOREIGN` (`extensions/dock/src/backend/MprisTypes.hpp`). A shared `Kogical.Mpris` module linked statically into several applets would register one URI twice inside plasmashell.
- **Single row only, no PNG skins.** Multi-row ("stripes") layouts and skin packs from older Plasma docks were left out; the background is drawn by the glass materials instead.

## Glass

- **Two glass paths.** Compositor glass (`extensions/glass/` + `crates/liquidglass`) refracts other windows; `libs/liquidglass-qml` can only refract what the app itself draws. Both share one optics source so they look the same.
- **Rust engine behind a C ABI.** The effect is a thin GPL adapter; the engine stays Apache-2.0 and testable without KWin (headless wgpu tests).
- **Apps only get glass on their own windows.** The effect matches a request to a window through the caller's process id.

## Battery and scintilla

- **Standards before vendor protocols.** Kernel `power_supply`, UPower, BlueZ, BLE GATT and the HID Power/Battery pages win; vendor drivers run only for devices nothing else reports.
- **Vendor drivers stay read-only and match narrowly.** They write requests to real receivers; a stray report to a keyboard interface can toggle its LEDs, and some vendor opcodes reconfigure or reset devices. See [scintilla/vendors.md](../scintilla/vendors.md).
- **The udev rule never covers boot-keyboard interfaces**, so no session process can read raw keystrokes through it.
