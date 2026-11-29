<!--
SPDX-FileCopyrightText: 2026 Kogical
SPDX-License-Identifier: Apache-2.0 OR MIT
-->

# Device Compatibility & Support Roadmap

This document tracks two things for `scintilla`:

1. **[Tested Hardware](#tested-hardware)** — physical devices actually verified against `scintilla`.
2. **[Candidate Devices & Protocols](#candidate-devices--protocols)** — protocols and hardware families worth adding next, prioritized by impact on Linux desktop users.

> Most proprietary drivers under `src/vendors/` are best-effort implementations written from public documentation and community reverse-engineering. Only devices in the [Tested Hardware](#tested-hardware) table have been verified on real hardware.

---

## Tested Hardware

Status legend:

- **Working** — discovered and reports battery level accurately.
- **Partial** — discovered (e.g. name/PID identified or stubbed), but battery telemetry is missing or incomplete.
- **Broken** — fails to discover or reports wrong values.

| Device | Category | Connection | Provider / Driver | Status | Notes |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Google Pixel 9** | Phone | Bluetooth | `bluez` / `upower` | Working | Reports battery level over Bluetooth. Wi-Fi support via KDE Connect is tracked in [#11](https://github.com/kogical/fluctus/issues/11). |
| **Keychron M6** | Mouse | 2.4 GHz Link-KM dongle (`3434:d029`, mouse `3434:d060`) | `vendor-keychron` (`hidraw`) | Partial | Paired-device lookup (`B5 03`) identifies the mouse name, but the mouse answers neither `B3 06` nor `51 06`; battery read protocol is still unknown (see [HALL-OF-SHAME.md](../HALL-OF-SHAME.md#keychron--24-ghz--wired-mode-vid-0x3434)). |

### Adding a tested device

If you test `scintilla` on physical hardware, please open a PR adding a row to the table above with:

- Model name and category
- Connection type (Bluetooth, BLE, 2.4 GHz dongle with USB `VID:PID`, USB wired, Wi-Fi, etc.)
- Provider or vendor module used
- Status (`Working`, `Partial`, or `Broken`) and any quirks (e.g. udev rules needed, coarse steps, sleep behavior)

---

## Implemented Providers & Protocols (Untested on Physical Hardware)

The following providers and best-effort vendor drivers are implemented in `scintilla` (unit-tested with protocol fixtures, awaiting physical hardware verification in the [Tested Hardware](#tested-hardware) table above).

### 1. Desktop & Network Providers (`src/providers/`)

| Provider | Feature Flag | Device Types | Transport / Interface | Reference |
| :--- | :--- | :--- | :--- | :--- |
| **KDE Connect** | `kdeconnect` | Phones, tablets, laptops | Session D-Bus (`org.kde.kdeconnect`, `/modules/kdeconnect/devices/<id>/battery`, event-driven `refreshed` signal; correlates with BlueZ by name) | [fluctus#11](https://github.com/kogical/fluctus/issues/11) |
| **GSConnect** | `gsconnect` | Phones, tablets | Session D-Bus (`org.gnome.Shell.Extensions.GSConnect.Plugin.Battery`, event-driven `PropertiesChanged`) | [GSConnect](https://github.com/GSConnect/gnome-shell-extension-gsconnect) |
| **NUT (Network UPS Tools)** | `nut` | UPS, PDU | TCP (`upsd`, RFC 9271, default `127.0.0.1:3493`) | [networkupstools.org](https://networkupstools.org/) |
| **iOS / iPadOS over USB** | `upower` | iPhones, iPads | Covered via `upower` + `libimobiledevice` / `usbmuxd` once the host is trusted | [libimobiledevice](https://libimobiledevice.org/) |

### 2. Bluetooth Audio — Multi-Cell Earbuds & Headphones (`src/vendors/`, RFCOMM / L2CAP)

| Vendor / Family | Feature Flag | Transport | Multi-Cell | Notes & Open-Source References |
| :--- | :--- | :--- | :---: | :--- |
| **Anker Soundcore** (Liberty, Space, Life) | `vendor-soundcore` | RFCOMM | L / R | Based on [`OpenSCQ30`](https://github.com/Oppzippy/OpenSCQ30). |
| **Nothing Ear / CMF Buds** | `vendor-nothing-ear` | RFCOMM | L / R / Case | Based on [`nothing-ear`](https://github.com/pedrordgs/nothing-ear) and [`BudsLink`](https://github.com/maniacx/BudsLink). |
| **Google Pixel Buds** | `vendor-pixel-buds` | RFCOMM | L / R / Case | Google Fast Pair Message Stream (`0x03 0x03`). |
| **OnePlus Buds / OPPO Enco / Realme Buds** | `vendor-oneplus-buds` | RFCOMM | L / R / Case | HeyMelody protocol based on [`QuickBuds`](https://github.com/spizganed/QuickBuds). |
| **Huawei FreeBuds** | `vendor-huawei-freebuds` | RFCOMM | L / R / Case | TLV protocol based on `OpenFreebuds` / `freebuds-client`. |
| **Apple AirPods / Beats (L2CAP AACP + BLE)** | `vendor-apple-airpods` | L2CAP (`0x1001`) + BLE | L / R / Case | Active L2CAP AACP (1% precision, [`LibrePods`](https://github.com/kavishdevar/librepods)) with passive BLE Continuity fallback. |

### 3. Wireless Headsets — 2.4 GHz USB Dongles (`src/vendors/`, `hidraw`)

| Vendor / Family | Feature Flag | USB VID(s) | Notes & References |
| :--- | :--- | :--- | :--- |
| **HyperX** (Cloud II / III / Alpha Wireless) | `vendor-hyperx` | `0x0951`, `0x03F0` | Based on [`HeadsetControl`](https://github.com/Sapd/HeadsetControl). |
| **Jabra** (Link 370 / 380 / 390 dongles) | `vendor-jabra` | `0x0B0E` | Jabra GN HID protocol (`HeadsetControl`). |
| **Logitech G Headsets** (G533, G733, G933, G935, G Pro X) | `vendor-logitech` | `0x046D` | HID++ 2.0 `0x1001` Battery Voltage + `0x1000` / `0x1004`. |
| **EPOS / Sennheiser** (GSP 370, GSP 670, H3PRO Hybrid) | `vendor-epos` | `0x1395` | Based on `HeadsetControl`. |
| **Audeze** (Maxwell) | `vendor-audeze` | `0x3329` | Airoha Output Report `0x06` / Input Report `0x07` (`HeadsetControl`). |
| **Sony PULSE 3D / INZONE** | `vendor-sony-hid` | `0x054C` | Report `0xB0` (`HeadsetControl`). |

### 4. Wireless Mice & Keyboards — 2.4 GHz Dongles (`src/vendors/`, `hidraw`)

| Vendor / OEM Platform | Feature Flag | Notes & Open-Source References |
| :--- | :--- | :--- |
| **CompX / Aurora OEM Mice** (Lamzu, VXE, VGN, ATK, Ninjutso) | `vendor-compx` | Shared 17-byte CX52850 protocol (`lamzu-ctl`, `Wireless-Device-Battery-Monitor`). |
| **Glorious** (Model O / O- / D / D- / I 2 Wireless) | `vendor-glorious` | Feature report `mxw` query + Model I 2 `0x06 0xFB` parser. |
| **ASUS ROG / TUF** (Gladius III, Harpe Ace, Keris, ROG keyboards) | `vendor-asus-rog` | `[0x00, 0x12, 0x07]` vendor HID query (`0x0B05`). |
| **Endgame Gear** (XM2we, XM2w 4K, OP1w 4K) | `vendor-endgame-gear` | `[0x00, 0x03, 0x01]` vendor HID query (`0x3367`). |
| **Pulsar** (X2 V2, X2H, X2A, Xlite V3/V4) | `vendor-pulsar` | `0x08 0x03` fallback for kernels without mainline `hid-pulsar` (`0x3710`). |
| **NuPhy / MonsGeek / AULA** (2.4 GHz mechanical keyboards) | `vendor-nuphy` | Vendor raw HID query (`0x19F5`, `0x3151`). |

### 5. Other Peripherals

| Category | Status / Notes |
| :--- | :--- |
| **Xbox Wireless Adapter (`xone`) & Bluetooth (`xpadneo`)** | Already covered automatically via `sysfs` / `UPower` when the kernel driver is installed. |
| **PlayStation DualSense / DualShock, Switch Pro / Joy-Con, Wacom, Apple Magic peripherals** | Already covered automatically via mainline kernel drivers (`hid-playstation`, `hid-nintendo`, `hid-wacom`, `hid-apple`) in `sysfs`. |
| **Wireless drawing tablets (Huion, XP-Pen, Xencelabs)** | Not exposed in `sysfs`; battery reports live in raw `hidraw` packets (see [OpenTabletDriver](https://opentabletdriver.net/)). Lower priority unless requested. |
