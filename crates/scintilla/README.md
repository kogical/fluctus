# scintilla

**Find connected devices and read their batteries, from async Rust**

`scintilla` (Latin for "spark") is a Tokio crate that discovers connected peripherals and reads their battery levels, including devices with several cells (earbuds and their case, split keyboards, dual-battery docks). Devices whose battery it can't read still come back, marked as connected, so your UI can show them anyway.

It lives in the [Fluctus](https://github.com/kogical/fluctus) monorepo, where it powers Fluctus Battery, but depends on nothing from Plasma, Qt or Fluctus.

## Where batteries come from

Open, standard interfaces first:

- **Linux sysfs** (`/sys/class/power_supply`): laptops, USB-C PD, and every peripheral with a mainline kernel driver (`hid-playstation`, `hid-logitech-hidpp`, `hid-apple`, `hid-nintendo`, `hid-steelseries`, `hid-corsair-void`, `hid-wacom`, `xpadneo`, …).
- **UPower** over D-Bus.
- **BlueZ** over D-Bus: every connected Bluetooth device, with GATT Battery Service and hands-free battery reports.
- **BLE GATT Battery Service** read directly, so a split keyboard reports each half instead of one flattened number.
- **USB HID Power Device and Battery System pages**, through a pure-Rust hidraw reader.
- **KDE Connect**, **GSConnect** and **Network UPS Tools** for phones, tablets and UPSes.

For hardware that ignores all of these, opt-in vendor drivers speak the manufacturer's own protocol. The [Hall of Shame](HALL-OF-SHAME.md) lists who and why.

Only Linux has providers today. On macOS and Windows the crate builds, but `Manager::devices()` returns an empty list.

## Quick start

```rust
use std::time::Duration;
use scintilla::{Manager, PowerState, WatchEvent, WatchMode};

#[tokio::main]
async fn main() -> scintilla::Result<()> {
    let manager = Manager::new().await?;

    // Every connected device, readable or not.
    for device in manager.devices().await? {
        match &device.power {
            PowerState::Available(report) => {
                println!("{}: {:?}% ({:?})", device.name, report.primary_percentage(), report.source);
            }
            PowerState::Unavailable { reason } => {
                println!("{}: connected, battery unreadable ({reason:?})", device.name);
            }
        }
    }

    // Already discover devices another way? Ask by native id instead:
    // a Bluetooth MAC, /dev/hidraw*, a /sys path, or usb:vid:pid.
    if let Some(power) = manager.power_by_id("AA:BB:CC:DD:EE:FF").await? {
        println!("Power state: {power:?}");
    }

    // Watch one device: event-driven when the source supports it, polling otherwise.
    // Dropping `watch` stops every listener and poll loop for it.
    let mut watch = manager
        .watch_id("AA:BB:CC:DD:EE:FF", WatchMode::Auto { poll_interval: Duration::from_secs(60) })
        .await?;
    while let Some(event) = watch.recv().await {
        match event {
            WatchEvent::Updated { device, power } => println!("{} -> {power:?}", device.name),
            WatchEvent::Error(err) => eprintln!("Read error: {err}"),
            WatchEvent::Disconnected(addr) => println!("Disconnected: {addr:?}"),
        }
    }
    Ok(())
}
```

## When a device needs permission

Reading `/dev/hidraw*` (2.4 GHz receivers, USB HID batteries) needs a udev rule. The crate ships one, [udev/70-scintilla.rules](udev/70-scintilla.rules), that grants the logged-in user access and never covers keyboard interfaces. Without it the device still comes back, as `PermissionDenied`, and `device.udev_setup()` gives your UI everything it needs to fix that:

```rust
use scintilla::UdevApplyOutcome;

if let Some(setup) = device.udev_setup() {
    println!("{}", setup.summary());      // a short headline
    println!("{}", setup.guide_text());   // "You only need to do this once."
    let rules = setup.rules();            // for a "Copy rules" button
    let help = setup.learn_more_text();   // full manual steps

    if setup.can_apply() {                // one-click install through Polkit
        match scintilla::udev::try_apply(setup.rules()).await {
            UdevApplyOutcome::Applied => { /* query devices again */ }
            UdevApplyOutcome::Cancelled => {}
            UdevApplyOutcome::Unsupported { .. } => { /* show `help` */ }
            UdevApplyOutcome::Failed { message } => eprintln!("{message}"),
        }
    }
    let _ = (rules, help);
}
```

Rules added this way go to `/etc/udev/rules.d/71-scintilla-local.rules`, merged with any already there. C and C++ hosts get the same through the `ffi` feature and [include/scintilla.h](include/scintilla.h).

## Feature flags

Everything is on by default (`full`). Turn off default features and pick providers (`sysfs`, `upower`, `bluez`, `kdeconnect`, `gsconnect`, `nut`, `hidraw`), vendor drivers (`vendors`, or single `vendor-<name>` features), `serde` for the public types, or `ffi` for the C ABI. The full list is in [Cargo.toml](Cargo.toml).

## Tested hardware

Most vendor drivers were written from community reverse-engineering and have not run on real hardware. These have:

| Device | Connection | Source | Status |
| --- | --- | --- | --- |
| Google Pixel 9 | Bluetooth | `bluez`, `upower` | Works |
| Keychron M6 | 2.4 GHz Link-KM receiver (`3434:d029`, mouse `3434:d060`) | `vendor-keychron` | Partial: identified by name; the battery level answers only sometimes and isn't yet confirmed against Keychron's app |

Tested a device? Open a pull request adding a row with its connection (and USB `VID:PID`), the source or driver used, and what works. A device that reports nothing or a wrong value is worth an issue with a capture, too.

## Contributing

How the crate is built, and the rules for vendor drivers (read-only, narrow matching): [docs/scintilla/](../../docs/scintilla/architecture.md).

## License

Dual-licensed under [Apache-2.0](../../LICENSE) or [MIT](LICENSE-MIT), at your option.
