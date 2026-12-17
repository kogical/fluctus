# scintilla architecture

Verified: 2026-12-17 · Covers: `crates/scintilla/src`, `crates/scintilla/include/scintilla.h`, `crates/scintilla/Cargo.toml`

How the crate discovers devices, merges what several Linux subsystems say about one device, and watches batteries.

## Principles

- **Async on Tokio only.** Every I/O path is `async`; blocking syscalls (hidraw ioctls, Bluetooth sockets, SDP, serial) run in `spawn_blocking` with a deadline. There are no sync wrappers.
- **Stub first.** Every connected device is returned, with `PowerState::Available(report)` or `PowerState::Unavailable { reason }`, so a UI can show a device even when its battery can't be read.
- **Standards before vendor protocols.** Kernel `power_supply`, UPower, BlueZ, BLE GATT Battery Service and HID Power/Battery pages come first; vendor drivers in `src/vendors/` are the last resort.
- **Watches are RAII.** Dropping a `BatteryWatch` aborts its task and with it every D-Bus subscription or poll loop.
- **No Plasma, Qt or Fluctus dependency.** The crate must stay usable, and extractable, on its own.

## Layout

| Path | Role |
| --- | --- |
| `src/manager.rs` | `Manager`, `ManagerConfig`: discovery, lookups by address or native id, watches, the vendor cache |
| `src/providers/` | One module per source: `sysfs`, `upower`, `bluez`, `kdeconnect`, `gsconnect`, `nut`, `hidraw`, plus the `rfcomm`, `l2cap` and `bt_socket` transports |
| `src/vendors/` | Vendor drivers behind `vendor-<name>` features; see [vendors.md](vendors.md) |
| `src/correlate.rs` | Merges observations into devices |
| `src/model.rs` | Public types, `BatteryReport::quality_score()` |
| `src/watch.rs` | `BatteryWatch`, `WatchMode`, `WatchStrategy` |
| `src/udev.rs` | Permission help for UIs; see [permissions.md](permissions.md) |
| `src/ffi.rs` | The C ABI behind the `ffi` feature; header written by hand in `include/scintilla.h` |

Only Linux has providers. Elsewhere the crate builds, `Manager::devices()` returns nothing and Linux transports return `Error::Unsupported`; vendor parsers are plain functions and work everywhere.

## Correlation

- One mouse can show up in BlueZ `Device1` and `Battery1`, UPower, `/sys/class/power_supply` and `/dev/hidraw*` at once. Each provider emits raw observations carrying every address it knows.
- `correlate.rs` merges observations that share any strong identity (normalized Bluetooth MAC, hidraw path, sysfs path, UPower path, or USB vendor, product and serial or bus address) with a union-find, so the result doesn't depend on provider order.
- A kernel `power_supply` from a HID driver carries the path of its HID device, which is also the parent of that device's hidraw nodes; that is how `hidpp_battery_0` and a receiver's hidraw stub become one device.
- When several reports exist, `quality_score()` picks one: source priority (`KdeConnect`/`GsConnect`, then `BleGattBas`, `Sysfs`, `Nut`, `UPower`, `BluezBattery1`, `HidPowerPage`, `Vendor`), +40 for multi-cell reports, +5 for a known charging state. Among stubs, actionable reasons (permission denied, asleep, feature disabled) win.
- Cross-transport duplicates (a phone over Bluetooth and KDE Connect) stay separate unless `ManagerConfig::deduplicate_by_accuracy` is set or `deduplicate_by_accuracy()` is called.

## Probing cost

- Vendor drivers write to receivers and open Bluetooth connections, so: hidraw nodes whose HID device already has a kernel `power_supply` are never probed; each physical device's interfaces are tried in order until one answers; devices are probed in parallel, each bounded by `ManagerConfig::probe_timeout`.
- `Manager::devices()` reuses a vendor reading for `vendor_cache_ttl` (120 s by default); "needs permission" is never cached, and `clear_cache()` forgets everything. Lookups by address or id and watch refreshes probe only that device and skip the cache.

## Watches

- `WatchMode::Auto { poll_interval }` is event-driven when the device comes from UPower, BlueZ `Battery1` or BLE GATT over D-Bus (`PropertiesChanged`), KDE Connect (`refreshed`) or GSConnect (`org.gtk.Actions.Changed`), listening only to that device's own objects; otherwise it polls. `EventOnly` fails with `Error::Unsupported` when only polling would work; `PollingOnly(interval)` always polls.
- Either way only real `PowerState` changes are emitted. A BLE GATT value changes on D-Bus only when BlueZ reads it or gets a notification.
- `watch.strategy()` and `watch.is_polling()` report what was chosen.

## Testing

`just scintilla test` runs the crate's tests (protocol parsers use captured fixtures, no hardware); CI also checks `--no-default-features` and `--all-features`. Hardware checks need a person; see the human-in-the-loop note in [dev/setup.md](../dev/setup.md).
