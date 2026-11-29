# Adding a Vendor Module

Each proprietary vendor driver lives in its own self-contained file under `src/vendors/` behind a Cargo feature flag.

## Steps

1. **Create `src/vendors/<vendor>.rs`** with SPDX headers (`Apache-2.0 OR MIT`).
2. **Keep protocol framing pure and unit-tested:** Put packet builders and response parsers in plain functions so `cargo test` verifies them without physical hardware.
3. **Implement the appropriate trait:**
   - `HidVendorDriver` for USB / 2.4 GHz dongle devices accessed via `HidrawDevice`.
   - `BluetoothVendorDriver` for passive BLE `ManufacturerData` parsers or Classic Bluetooth RFCOMM/SPP devices.
4. **Never issue destructive or write-only configuration opcodes.** Battery drivers must remain strictly read-only.
5. **Match narrowly.** `matches()` must check the product IDs (or a name you know) *and* the interface: output reports may only go to nodes with a vendor-defined collection (`info.has_vendor_collection()` / `has_collection(page, usage)`). A report-ID-0 write to a keyboard interface lands on its LED output report.
6. **Use `HidrawDevice::transact` with a strict `accept` check** (report ID, command echo, sequence number) so notifications and other apps' replies are skipped. For Bluetooth, use `bt_socket::with_rfcomm` / `with_l2cap` (or `vendors::rfcomm_query`) and read until your frame arrives: devices send ACKs and status first. Resolve RFCOMM channels from the service UUID via SDP (`candidate_channels`) instead of hard-coding them.
7. **Handle `Error::PermissionDenied` explicitly** with `vendors::permission_stub(&err)` so UIs can surface actionable permission hints.
8. **Prefer the kernel.** When a kernel driver registers a `power_supply` for the device, the manager skips vendor probing automatically; if the kernel exposes something else (like OpenRazer's `charge_level`), read that first.
6. **Register the module:**
   - Add `vendor-<name>` to `Cargo.toml` and include it in the `vendors` meta-feature.
   - Export `pub mod <vendor>;` and register it in `hid_drivers()` or `bluetooth_drivers()` in `src/vendors/mod.rs`.
   - If the vendor uses `hidraw`, add a marking line for its USB Vendor ID (and product IDs, for vendors that also make keyboards) to `udev/70-scintilla.rules`.
   - Document the protocol and why it's needed in `HALL-OF-SHAME.md`.
