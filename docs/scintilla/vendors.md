# Vendor drivers

Verified: 2026-12-17 · Covers: `crates/scintilla/src/vendors`, `crates/scintilla/src/providers/hidraw.rs`, `crates/scintilla/src/providers/bt_socket.rs`, `crates/scintilla/Cargo.toml`, `crates/scintilla/udev/70-scintilla.rules`, `crates/scintilla/HALL-OF-SHAME.md`

How to add or change a driver for a device that ignores the battery standards, without endangering the device.

## Why this is risky

Vendor drivers send requests to real receivers, headsets and earbuds. A report written to the wrong interface lands somewhere else: a report-ID-0 write to a keyboard interface hits its LED output report, and some vendor opcodes reconfigure or reset the device. Most drivers were written from community reverse-engineering and have not run on physical hardware; the crate README says so to users.

## Rules for every driver

- **Read-only.** Send only queries. Never send configuration, write or reset opcodes, even ones a reference tool uses.
- **Match narrowly.** `matches()` checks the product ids (or a name you know) and the interface: output reports may go only to nodes with a vendor-defined collection (`info.has_vendor_collection()` or `has_collection(page, usage)`). Vendors that also make keyboards are matched by product id, not vendor id alone.
- **Accept only your answer.** Use `HidrawDevice::transact` with a strict `accept` check (report id, command echo, sequence number), so notifications and other apps' replies are skipped.
- **Bluetooth:** use `bt_socket::with_rfcomm` / `with_l2cap` or `vendors::rfcomm_query`, read until your own frame arrives (devices send ACKs and status first), and resolve RFCOMM channels from the service UUID with `candidate_channels` instead of hard-coding them.
- **Report missing permission.** Map `Error::PermissionDenied` through `vendors::permission_stub(&err)` so the UI shows *Needs access* instead of nothing.
- **Prefer the kernel.** If a kernel driver registers a `power_supply`, the manager skips vendor probing by itself. If the kernel exposes something else (OpenRazer's `charge_level`), read that first.
- **Keep framing pure.** Packet builders and response parsers are plain functions with unit tests over captured bytes, so `cargo test` covers them without hardware.

## Adding a driver

1. Create `src/vendors/<vendor>.rs` with the `Apache-2.0 OR MIT` SPDX header, citing the project the protocol comes from.
2. Implement `HidVendorDriver` (USB and 2.4 GHz receivers over hidraw; optional `identify()` names the device behind a receiver) or `BluetoothVendorDriver` (BLE advertisements, RFCOMM or L2CAP).
3. Add the `vendor-<name>` feature to `Cargo.toml` and include it in the `vendors` meta-feature.
4. Add `pub mod <vendor>;` and register the driver in `hid_drivers()` or `bluetooth_drivers()` in `src/vendors/mod.rs`.
5. For hidraw vendors, add a marking line for the USB vendor id (and product ids, for vendors that also make keyboards) to `udev/70-scintilla.rules`.
6. Add the vendor to `HALL-OF-SHAME.md`: what they do instead of the standard, and what they could have done.

## Testing on hardware

A driver is "tested" only when it ran against the physical device. Add it to the *Tested hardware* table in `crates/scintilla/README.md` with the connection (and USB `VID:PID`), the provider or driver and whether it works. Asking a person to wake or move a device follows the human-in-the-loop note in [dev/setup.md](../dev/setup.md).
