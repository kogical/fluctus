# Hall of Shame — Non-Standard Battery Protocols

Reporting a battery level requires an unsigned integer (`0..=100`) and a charging state. Open, royalty-free standards for this have existed for decades:

- **USB HID Usage Page `0x85` (Battery System)** — standardized in 1997.
- **Bluetooth GATT Battery Service (`0x180F` / `0x2A19`)** — standardized in 2011, including native support for multiple cells.
- **Bluetooth HFP `AT+BIEV`** — standardized by the Bluetooth SIG.

Every manufacturer listed below chose to ignore those standards on at least part of their product line, forcing Linux userspace tools to maintain reverse-engineered protocol drivers under `src/vendors/`.

> **Disclaimer:** Most vendor drivers in `scintilla` are best-effort implementations based on community reverse-engineering and public documentation, not tested on physical hardware. PRs with real-world fixes and captures are always welcome.

---

## Manufacturers

### Razer (VID `0x1532`)
- **What they do:** Require 90-byte USB HID Feature Reports (`Report ID 0x00`) containing a status byte, per-generation transaction ID (`0x1F` / `0x3F`), command class (`0x07`), command ID (`0x80` battery / `0x84` charging), and a manual XOR checksum of bytes `2..=87` in byte `88`. Battery values are scaled `0..=255` instead of `0..=100`, and HyperSpeed dongles report sleeping peripherals as `0`.
- **What they could have done:** Exposed USB HID Usage Page `0x85`, Usage `0x66` (`RemainingCapacity`).
- **Driver:** `src/vendors/razer.rs` (based on `OpenRazer`).

### Apple — Audio Division (AirPods / Beats, Company ID `0x004C`)
- **What they do:** Omit Bluetooth GATT Battery Service (`0x180F`) entirely. Left, Right, and Case battery levels are instead sent over L2CAP PSM `0x1001` (Apple Accessory Protocol, AACP), after a handshake and a notification subscription, or broadcast inside proprietary BLE Continuity advertisements (`Company ID 0x004C`, type `0x07`) behind rotating MAC addresses.
- **What they could have done:** Exposed standard GATT `0x180F` with three `0x2A19` characteristics.
- **Driver:** `src/vendors/apple_airpods.rs` (AACP over L2CAP, from `LibrePods`; Continuity parsing as in `OpenPods` as a fallback).

### Corsair (VID `0x1B1C`)
- **What they do:** Several incompatible vendor HID protocols: `C9 64` on the Void family (with the boom-mic state packed into the battery byte) and the "Bragi" property protocol (`00 02 09 02 0F`, battery in tenths of a percent) on newer headsets and Slipstream receivers. Malformed write commands can reset devices; `scintilla` only sends read requests.
- **What they could have done:** Standard USB HID Usage Page `0x85`.
- **Partial credit:** Linux 6.13+ ships `hid-corsair-void`, which `scintilla` reads via `sysfs`.
- **Driver:** `src/vendors/corsair.rs` (based on `HeadsetControl`).

### SteelSeries (VID `0x1038`)
- **What they do:** Per-generation proprietary `hidraw` queries (`06 18` on the Arctis 7, `00 b0` on the Nova 7, `06 b0` on the Nova Pro Wireless), mixing percentages, `0..=4` and `0..=8` steps, and status bytes at different offsets per SKU.
- **What they could have done:** Standard USB HID Usage Page `0x85` (a `hid-steelseries` series covering the Arctis lineup is under review upstream).
- **Driver:** `src/vendors/steelseries.rs` (based on `HeadsetControl`; only known headset PIDs are probed).

### Keychron — 2.4 GHz & Wired Mode (VID `0x3434`)
- **What they do:** Over Bluetooth, Keychron peripherals generally comply with GATT `0x180F`. Over USB-C or a Keychron receiver, however, they switch to undocumented vendor HID reports on a vendor collection (`0xFFC1`, or `0xFF0A` for 4K/8K mice), with several protocol generations: `B3 06` → `B4 06` (level in byte 20) on the Ultra-Link 8K, feature report `51 06` on wired 1K mice, and something else again on the Link-KM. The receivers ignore their interrupt OUT endpoint; requests must go out as `SET_REPORT` control transfers.
- **What they could have done:** Exposed standard USB HID Usage Page `0x85` on the receiver just as they already expose GATT `0x180F` over BLE.
- **Driver:** `src/vendors/keychron.rs` (from `keychron-battery-dkms`, `tailglow` and Keychron Launcher's web app). On a Link-KM (`3434:d029`) the paired-device lookup (`B5 03`) is verified and names the mouse (an M6, `3434:d060`), and that mouse ignored both `B3 06` and `51 06` for a long time before answering `B3 06` on 2026-11-29 (level in byte 20); why it sometimes stays silent is still unknown.
- **Transport quirk:** during testing a Link-KM answered only interrupt OUT in one power cycle and only `SET_REPORT` in another, so `scintilla` tries both. Keychron's Launcher failed on this M6 with *"The driver cannot be used after the device enters sleep mode"* for the same reason `scintilla` did: in those sessions the mouse never answered `B3 06`. A `usbhid.quirks` boot parameter does **not** fix it.

### Logitech (VID `0x046D`)
- **What they do:** Proprietary HID++ 1.0/2.0 protocol with three separate battery feature IDs (`0x1000` Battery Status, `0x1001` Battery Voltage, `0x1004` Unified Battery) requiring runtime feature-index discovery, plus Logitech G headsets that abandon HID++ for separate raw HID reports.
- **Partial credit:** Linux's mainline `hid-logitech-hidpp` kernel driver covers a wide range of Unifying/Bolt/Lightspeed devices via `sysfs`, which `scintilla` prefers whenever available.
- **Driver:** `src/vendors/logitech.rs` (userspace HID++ 2.0 fallback).

### Sony — Audio Division (WH-1000XM / WF-1000XM)
- **What they do:** Refuse to report multi-cell (Left/Right/Case) battery telemetry over BLE GATT `0x180F`, requiring a custom escaped, acknowledged framed protocol over Classic Bluetooth RFCOMM (`96cc203e-…` for V1, a second service and new command codes for the XM5-era V2).
- **Partial credit:** Sony's PlayStation team upstreamed an official Linux kernel driver (`hid-playstation`) for DualSense/DualShock controllers, which works out of the box via `sysfs`.
- **Driver:** `src/vendors/sony_audio.rs` (framing and commands from Gadgetbridge).

### Samsung — Galaxy Buds
- **What they do:** Ignore BLE GATT `0x180F` for multi-cell telemetry and emit Left/Right/Case battery inside framed binary `0x61` (`MSG_ID_EXTENDED_STATUS_UPDATED`) packets over Classic Bluetooth RFCOMM/SPP.
- **Driver:** `src/vendors/samsung_buds.rs` (based on `GalaxyBudsClient`).

### Bose (QuietComfort / Ultra)
- **What they do:** Wrap battery queries inside BMAP (Bose Mobile Audio Protocol, `[0x02, 0x02, 0x01, 0x00]`) over RFCOMM/BLE instead of exposing standard GATT `0x180F`.
- **Driver:** `src/vendors/bose.rs`.

### Anker Soundcore (Liberty / Space / Life)
- **What they do:** Hide Left/Right earbud battery states behind custom `08 EE 00 00 00` / `09 FF 00 00 01` framed RFCOMM packets with a wrapping 8-bit checksum instead of GATT `0x180F`.
- **Driver:** `src/vendors/soundcore.rs` (based on `OpenSCQ30`).

### Nothing Ear / CMF Buds
- **What they do:** Require `55 60 01 07 C0` framed RFCOMM packets with CRC-16/MODBUS checksums to read Left, Right, and Case battery levels.
- **Driver:** `src/vendors/nothing_ear.rs` (based on `nothing-ear` and `BudsLink`).

### Google Pixel Buds
- **What they do:** Report Left/Right/Case battery over Google Fast Pair Message Stream (`0x03 0x03 0x00 0x03`) RFCOMM packets rather than multi-cell GATT `0x180F`.
- **Driver:** `src/vendors/pixel_buds.rs`.

### OnePlus Buds / OPPO Enco / Realme Buds
- **What they do:** Require custom `0xAA` framed HeyMelody RFCOMM packets (`0x04 0x01`) for Left/Right/Case telemetry.
- **Driver:** `src/vendors/oneplus_buds.rs` (based on `QuickBuds`).

### Huawei FreeBuds
- **What they do:** Expose Left/Right/Case battery only inside `0x5A` framed TLV packets with CRC-16/XMODEM checksums over RFCOMM SPP (channel 16).
- **Driver:** `src/vendors/huawei_freebuds.rs` (based on `OpenFreebuds`).

### HyperX (VID `0x03F0`), Jabra (VID `0x0B0E`), EPOS / Sennheiser (VID `0x1395`), Audeze (VID `0x3329`), Sony PULSE 3D (VID `0x054C`)
- **What they do:** Each uses its own proprietary format instead of USB HID Usage Page `0x85`: HyperX `21 BB` / `06 FF BB` requests, Jabra's framed GN protocol, Audeze's Airoha messages read back with `GET_REPORT(Input)`, a PULSE 3D dongle that only reports on change, and an EPOS GSP 370 that reports over its USB *serial* port rather than HID at all.
- **Drivers:** `src/vendors/hyperx.rs`, `src/vendors/jabra.rs`, `src/vendors/epos.rs`, `src/vendors/audeze.rs`, `src/vendors/sony_hid.rs` (based on `HeadsetControl`). Sony INZONE headsets use yet another framed protocol and are not supported yet.

### CompX / Aurora OEM Mice (VID `0x3554` / `0x373B`), Glorious (VID `0x320F` / `0x258A` / `0x093A`), ASUS ROG (VID `0x0B05`), Endgame Gear (VID `0x3367`), Pulsar (VID `0x3710`), NuPhy / MonsGeek / AULA (VID `0x19F5` / `0x3151`)
- **What they do:** Omit USB HID Usage Page `0x85` on 2.4 GHz receivers in favor of undocumented 17-, 32-, 64-, or 65-byte vendor HID reports.
- **Partial credit:** A `hid-pulsar` kernel driver is under review on linux-input (2026); once a kernel binds it, `scintilla` reads its `power_supply` and skips `src/vendors/pulsar.rs`.
- **Drivers:** `src/vendors/compx.rs`, `src/vendors/glorious.rs`, `src/vendors/asus_rog.rs`, `src/vendors/endgame_gear.rs`, `src/vendors/pulsar.rs`, `src/vendors/nuphy.rs`.
