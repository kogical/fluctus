// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! NuPhy / MonsGeek / AULA 2.4 GHz wireless mechanical keyboard HID battery driver.
//!
//! Best-effort implementation covering NuPhy (`0x19F5`), MonsGeek / Akko
//! (`0x3151`), and AULA (`0x258A`) 2.4 GHz receivers via vendor raw HID
//! battery queries.

use std::time::Duration;

use crate::error::Error;
use crate::model::{BatteryReport, ChargingState, PowerState, ReadSource, UnavailableReason};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::{HidrawDevice, OutputPath};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver, leading_command};

/// NuPhy USB Vendor ID.
pub const VENDOR_ID_NUPHY: u16 = 0x19F5;
/// MonsGeek / Akko / Royuan USB Vendor ID.
pub const VENDOR_ID_MONSGEEK: u16 = 0x3151;

/// Sino Wealth VID used by AULA receivers (shared with many other brands, hence the name check).
pub const VENDOR_ID_AULA: u16 = 0x258A;

/// Vendor driver for NuPhy, MonsGeek, and AULA 2.4 GHz wireless keyboards.
#[derive(Debug, Default)]
pub struct NuphyDriver;

/// Builds a 32-byte NuPhy / Royuan vendor raw HID battery query (`[0x00, 0x05, 0x83]`).
#[must_use]
pub fn build_battery_query() -> Vec<u8> {
    let mut pkt = vec![0u8; 32];
    pkt[1] = 0x05;
    pkt[2] = 0x83;
    pkt
}

/// Parses a NuPhy / Royuan vendor HID battery response (`[_, 0x05, 0x83, pct, charging, ...]`).
#[must_use]
pub fn parse_battery_response(resp: &[u8]) -> Option<PowerState> {
    let pos = crate::vendors::leading_command(resp, [0x05, 0x83])?;
    let pct = *resp.get(pos + 2)?;
    if pct == 0 || pct == 0xFF {
        return Some(PowerState::Unavailable {
            reason: UnavailableReason::DeviceAsleep,
        });
    }
    if pct > 100 {
        return None;
    }
    let charging = match resp.get(pos + 3).copied() {
        Some(1) => ChargingState::Charging,
        Some(0) => ChargingState::Discharging,
        _ => ChargingState::Unknown,
    };
    Some(PowerState::Available(BatteryReport::single(
        f32::from(pct),
        charging,
        ReadSource::Vendor("nuphy".into()),
    )))
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for NuphyDriver {
    fn id(&self) -> &'static str {
        "nuphy"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        // Only the vendor (raw HID) interface: a report-ID-0 write to the keyboard interface
        // would land on its LED output report.
        let lower = info.name.to_ascii_lowercase();
        info.has_vendor_collection()
            && (matches!(info.vendor_id, VENDOR_ID_NUPHY | VENDOR_ID_MONSGEEK)
                || (info.vendor_id == VENDOR_ID_AULA && lower.contains("aula")))
    }

    fn read_power<'a>(
        &'a self,
        _info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            match dev
                .transact(
                    build_battery_query(),
                    OutputPath::Interrupt,
                    Duration::from_millis(250),
                    |r| leading_command(r, [0x05, 0x83]).is_some(),
                )
                .await
            {
                Ok(resp) => parse_battery_response(&resp),
                Err(Error::PermissionDenied { path }) => Some(PowerState::Unavailable {
                    reason: UnavailableReason::PermissionDenied { path },
                }),
                Err(_) => None,
            }
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_nuphy_battery() {
        let resp = [0x00, 0x05, 0x83, 85, 0x01];
        let power = parse_battery_response(&resp).unwrap();
        let report = power.report().unwrap();
        assert_eq!(report.primary_percentage(), Some(85.0));
        assert_eq!(report.cells[0].charging, ChargingState::Charging);
    }
}
