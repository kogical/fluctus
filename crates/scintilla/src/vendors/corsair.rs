// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Corsair wireless headsets (VID `0x1B1C`).
//!
//! From HeadsetControl (`lib/devices/corsair_void_rich.hpp`, `corsair_void_v2w.hpp`):
//!
//! - **Void / Void Pro / Void Elite / HS70 family:** output report `C9 64`, input report
//!   `64 00 <level|mic> B1 <status>`. Bit 7 of the level byte is the boom mic being raised
//!   (not charging). Status: 0 disconnected, 1 normal, 2 low, 4/5 charging. Linux 6.13+ ships
//!   `hid-corsair-void`, which `scintilla` reads via `sysfs` instead whenever it is bound.
//! - **Bragi headsets (Void Wireless V2, Virtuoso Max, HS80 Max):** 65-byte write
//!   `00 02 09 02 0F` (get property 0x0F, battery, from endpoint 0x09 = headset); the reply
//!   carries the level in tenths of a percent as little-endian `[4..=5]`.
//!
//! Only read-only requests are ever sent: malformed Corsair write commands can reset devices.

use std::time::Duration;

use crate::model::{BatteryReport, ChargingState, PowerState, ReadSource};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::{HidrawDevice, OutputPath};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver, asleep, permission_stub};

/// Corsair USB Vendor ID.
pub const VENDOR_ID: u16 = 0x1B1C;

/// Bragi-protocol headset receivers.
const BRAGI_HEADSETS: &[u16] = &[0x2a08, 0x2a02, 0x0a97];

const TIMEOUT: Duration = Duration::from_millis(500);
const MIC_UP_FLAG: u8 = 0x80;

/// `C9 64` battery request of the Void family.
#[must_use]
pub fn build_headset_battery_query() -> Vec<u8> {
    vec![0xC9, 0x64]
}

/// Bragi "get battery level" request (Report ID 0 + 64 bytes).
#[must_use]
pub fn build_bragi_battery_query() -> Vec<u8> {
    let mut pkt = vec![0u8; 65];
    pkt[1] = 0x02;
    pkt[2] = 0x09;
    pkt[3] = 0x02;
    pkt[4] = 0x0F;
    pkt
}

/// Parses a Void-family `64 00 <level> B1 <status>` reply.
#[must_use]
pub fn parse_headset_response(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 5 || resp[0] != 0x64 {
        return None;
    }
    let pct = resp[2] & !MIC_UP_FLAG;
    let charging = match resp[4] {
        0 => return Some(asleep()),
        1 | 2 => ChargingState::Discharging,
        4 | 5 => ChargingState::Charging,
        _ => return None,
    };
    if pct > 100 {
        return None;
    }
    Some(PowerState::Available(BatteryReport::single(
        f32::from(pct),
        charging,
        ReadSource::Vendor("corsair".into()),
    )))
}

/// Parses a Bragi battery-level reply (`[4..=5]` = tenths of a percent, little-endian).
#[must_use]
pub fn parse_bragi_response(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 6 || resp[1] != 0x02 {
        return None;
    }
    let tenths = u16::from_le_bytes([resp[4], resp[5]]);
    if tenths == 0 {
        return Some(asleep());
    }
    if tenths > 1000 {
        return None;
    }
    Some(PowerState::Available(BatteryReport::single(
        f32::from(tenths) / 10.0,
        ChargingState::Unknown,
        ReadSource::Vendor("corsair-bragi".into()),
    )))
}

/// Vendor driver for Corsair wireless headsets.
#[derive(Debug, Default)]
pub struct CorsairDriver;

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
fn is_void_family(info: &HidrawDeviceInfo) -> bool {
    let lower = info.name.to_ascii_lowercase();
    ["void", "hs70", "hs60", "hs75", "virtuoso"]
        .iter()
        .any(|n| lower.contains(n))
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for CorsairDriver {
    fn id(&self) -> &'static str {
        "corsair"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        info.vendor_id == VENDOR_ID
            && info.has_vendor_collection()
            && (BRAGI_HEADSETS.contains(&info.product_id) || is_void_family(info))
    }

    fn read_power<'a>(
        &'a self,
        info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            let result = if BRAGI_HEADSETS.contains(&info.product_id) {
                dev.transact(
                    build_bragi_battery_query(),
                    OutputPath::Interrupt,
                    TIMEOUT,
                    |r| r.len() >= 6 && r[1] == 0x02,
                )
                .await
                .map(|r| parse_bragi_response(&r))
            } else {
                dev.transact(
                    build_headset_battery_query(),
                    OutputPath::Interrupt,
                    TIMEOUT,
                    |r| r.len() >= 5 && r[0] == 0x64,
                )
                .await
                .map(|r| parse_headset_response(&r))
            };
            match result {
                Ok(state) => state,
                Err(err) => permission_stub(&err),
            }
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_void_and_bragi() {
        // Mic raised (bit 7) must not read as charging; status 1 = normal.
        let hs = parse_headset_response(&[0x64, 0x00, 0x80 | 65, 0xB1, 0x01]).unwrap();
        let report = hs.report().unwrap();
        assert_eq!(report.primary_percentage(), Some(65.0));
        assert_eq!(report.cells[0].charging, ChargingState::Discharging);
        let chg = parse_headset_response(&[0x64, 0x00, 40, 0xB1, 0x05]).unwrap();
        assert_eq!(
            chg.report().unwrap().cells[0].charging,
            ChargingState::Charging
        );
        assert!(
            parse_headset_response(&[0x64, 0x00, 40, 0xB1, 0x00])
                .unwrap()
                .is_stub()
        );

        let [lo, hi] = 825u16.to_le_bytes();
        let ss = parse_bragi_response(&[0x00, 0x02, 0x00, 0x00, lo, hi]).unwrap();
        assert_eq!(ss.report().unwrap().primary_percentage(), Some(82.5));
    }
}
