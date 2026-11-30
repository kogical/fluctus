# Architecture

`scintilla` is structured around four design principles:

1. **Fully async (Tokio only):** Every public and internal I/O path is `async fn`. There are no synchronous wrappers. Blocking Linux syscalls (`hidraw` ioctls, `AF_BLUETOOTH` sockets, SDP lookups, serial ports) are isolated inside `tokio::task::spawn_blocking`, always with a deadline.
2. **Stub-first discovery:** Devices are discovered independently of whether their battery can be read. Every connected device is returned with either `PowerState::Available(BatteryReport)` or `PowerState::Unavailable { reason }`.
3. **Standards before quirks:** Kernel `sysfs`, `UPower`, `BlueZ`, direct BLE GATT `0x180F`, and standard USB HID Usage Page `0x84`/`0x85` always take precedence over proprietary vendor drivers.
4. **RAII reactive watches:** `BatteryWatch` owns an `AbortHandle` for its background Tokio task. Dropping the handle immediately cancels all D-Bus subscriptions or polling loops.

---

## Discovery & Correlation Pipeline

A single physical peripheral frequently appears in multiple Linux subsystems simultaneously (for example, a Bluetooth mouse can appear in BlueZ `Device1`, BlueZ `Battery1`, UPower, `/sys/class/power_supply/hid-*-battery`, and `/dev/hidraw*`).

`scintilla` handles this in two stages:

1. **Raw observation collection (`src/manager.rs`):** Each enabled provider emits `RawObservation` records containing all known `DeviceAddress` aliases and whatever `PowerState` it could read.
2. **Identity graph merging (`src/correlate.rs`):** Observations sharing any strong identity (normalized Bluetooth MAC, `HidrawPath`, `SysfsPath`, `UPowerPath`, or USB `(vid, pid, serial/bus_addr)`) are merged transitively. When multiple battery reports exist for the same physical device, `BatteryReport::quality_score()` selects the richest one:
   - Multi-cell reports receive a `+40` bonus (so a 2-cell BLE GATT ZMK keyboard or 3-cell AirPods report beats a single-cell UPower/BlueZ summary), and reports with a known charging state receive a `+5` bonus.
   - Among single-cell reports, priority is: `KdeConnect`/`GsConnect` > `BleGattBas` > `Sysfs` > `Nut` > `UPower` > `BluezBattery1` > `HidPowerPage` > `Vendor`.
   - Cross-transport duplicates (such as a phone seen via both Bluetooth and KDE Connect / GSConnect) are returned separately by default; opt in via `ManagerConfig::deduplicate_by_accuracy` or call `scintilla::deduplicate_by_accuracy(devices)`.
   - Among `Unavailable` stubs, more actionable reasons (`PermissionDenied`, `DeviceAsleep`, `StackFeatureDisabled`) beat generic `UnsupportedProtocol`.

Kernel `power_supply` entries registered by a HID driver carry the canonical path of their HID device, which is also the parent of that device's hidraw nodes, so `hidpp_battery_0` and a receiver's hidraw stub merge into one device. Merging is a union-find over all observations, so it does not depend on provider order.

## Probing Cost

Vendor drivers write to USB receivers and open Bluetooth connections, so the manager limits them:

- **Kernel first:** hidraw nodes whose HID device already has a kernel `power_supply` are never probed.
- **Once per physical device:** interfaces of one device are probed in order until one returns a reading; devices are probed in parallel, each with `ManagerConfig::probe_timeout`.
- **Cached:** `Manager::devices()` reuses a vendor reading for `ManagerConfig::vendor_cache_ttl` (120 s by default; "needs permission" is never cached). `Manager::clear_cache()` forgets them.
- **Scoped:** `device_by_address`, `power_by_*` and every watch refresh only probe the device asked for, and bypass the cache.

---

## `BatteryWatch` Strategy Selection

When calling `Manager::watch_device(address, mode)`:

- **`WatchMode::Auto { poll_interval }`:** Uses `WatchStrategy::EventDriven` if the device is backed by `UPower`, `BluezBattery1`, or `BleGattBas` over D-Bus (`PropertiesChanged`), or by KDE Connect (`refreshed`) / GSConnect (`org.gtk.Actions.Changed`). Only signals from the device's own objects trigger a refresh. Otherwise falls back to `WatchStrategy::Polling(poll_interval)`. Either way only `WatchEvent::Updated` events for actual `PowerState` changes are emitted. A BLE GATT value only changes on D-Bus when BlueZ reads it or receives a notification.
- **`WatchMode::EventOnly`:** Requires a native event-driven source and returns `Err(Error::Unsupported(...))` if the device requires polling.
- **`WatchMode::PollingOnly(interval)`:** Forces periodic polling even if an event interface exists.

Call `watch.is_polling()` or `watch.strategy()` to inspect what was actually chosen. Dropping `BatteryWatch` immediately aborts the spawned Tokio task, freeing the event listener or polling loop.

---

## Linux Permissions (`udev` Rules)

- `sysfs`, `UPower`, and `BlueZ` work **unprivileged** out of the box.
- Direct `/dev/hidraw*` access (for standard HID Power Page `0x84`/`0x85` and USB/2.4 GHz vendor drivers) requires read/write access to the hidraw node. If permission is denied, `scintilla` does not drop the device — it returns `PowerState::Unavailable { reason: UnavailableReason::PermissionDenied { path } }`.

Packages install `udev/70-scintilla.rules` to `/usr/lib/udev/rules.d/`. It marks hidraw nodes of supported vendors and then grants the active session access to marked nodes **except boot-keyboard interfaces** (`bInterfaceProtocol` `01`), so no session process can read raw keystrokes through it. It takes two rules because udev requires all `ATTRS` keys of one rule to match the same parent device.

Rules a user adds (the UI's copyable command, `try_apply`) are *merged* into `/etc/udev/rules.d/71-scintilla-local.rules`. A file in `/etc` with the packaged file's name would replace it entirely.

```bash
sudo cp crates/scintilla/udev/70-scintilla.rules /usr/lib/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=hidraw
```

Consuming apps can also surface this automatically in their UI via `device.udev_setup()` (`summary()`, `guide_text()`, `rules()`, `learn_more_text()`, `can_apply()`) and install the rules on button click with `scintilla::udev::try_apply(...)` (or `scintilla_apply_udev_rules()` over FFI).
