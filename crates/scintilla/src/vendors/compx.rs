// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! CompX / Aurora OEM 2.4 GHz wireless mouse HID battery driver.
//!
//! Best-effort implementation based on `lamzu-ctl` and
//! `Wireless-Device-Battery-Monitor` covering the shared CompX 16-byte / 17-byte
//! CX52850 protocol used across Lamzu, VXE, VGN, ATK, and Ninjutso mice.

use std::time::{Duration, SystemTime};

use crate::error::Error;
use crate::model::{
    BatteryCell, BatteryReport, CellRole, ChargingState, PowerState, ReadSource, UnavailableReason,
};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::{HidrawDevice, OutputPath};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver};

/// CompX OEM USB Vendor ID (`0x3554`, shared by VXE, VGN, ATK, Lamzu, etc.).
pub const VENDOR_ID_COMPX: u16 = 0x3554;
/// Lamzu dedicated USB Vendor ID (`0x373B`).
pub const VENDOR_ID_LAMZU: u16 = 0x373B;

/// Vendor driver for CompX / Aurora OEM 2.4 GHz mice.
#[derive(Debug, Default)]
pub struct CompXDriver;

/// Computes the CompX CX52850 checksum (`0x55 - sum(bytes[..16])`).
#[must_use]
pub fn compx_checksum(bytes: &[u8]) -> u8 {
    let sum = bytes.iter().fold(0u8, |acc, &b| acc.wrapping_add(b));
    0x55u8.wrapping_sub(sum)
}

/// Builds a 17-byte CompX battery query (`Report ID 0x08`, `CMD_BATTERY = 0x04`).
#[must_use]
pub fn build_battery_query() -> Vec<u8> {
    let mut pkt = vec![0u8; 17];
    pkt[0] = 0x08; // Report ID
    pkt[1] = 0x04; // Get battery
    pkt[16] = compx_checksum(&pkt[..16]);
    pkt
}

/// Parses a 17-byte CompX battery response (`[0x08, 0x04, ..., pct, chg, v_hi, v_lo, ..., csum]`).
///
/// - `resp[6]`: battery percentage (`0..=100`, `0` when sleeping/disconnected)
/// - `resp[7]`: charging flag (`1` = charging, `0` = discharging)
/// - `resp[8..=9]`: optional big-endian voltage in mV
#[must_use]
pub fn parse_battery_response(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 10 || resp[0] != 0x08 || resp[1] != 0x04 {
        return None;
    }
    let pct = resp[6];
    if pct == 0 {
        return Some(PowerState::Unavailable {
            reason: UnavailableReason::DeviceAsleep,
        });
    }
    if pct > 100 {
        return None;
    }
    let charging = match resp[7] {
        1 => ChargingState::Charging,
        0 => ChargingState::Discharging,
        _ => ChargingState::Unknown,
    };
    let mv = u16::from_be_bytes([resp[8], resp[9]]);
    let voltage_mv = (2500..=4500).contains(&mv).then_some(u32::from(mv));
    Some(PowerState::Available(BatteryReport {
        cells: vec![BatteryCell {
            role: CellRole::Primary,
            percentage: Some(f32::from(pct)),
            coarse: None,
            charging,
            voltage_mv,
        }],
        source: ReadSource::Vendor("compx".into()),
        updated_at: SystemTime::now(),
    }))
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for CompXDriver {
    fn id(&self) -> &'static str {
        "compx"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        matches!(info.vendor_id, VENDOR_ID_COMPX | VENDOR_ID_LAMZU) && info.has_vendor_collection()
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
                    |r| r.len() >= 10 && r[0] == 0x08 && r[1] == 0x04,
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
    fn builds_and_parses_compx_battery() {
        let q = build_battery_query();
        assert_eq!(q.len(), 17);
        assert_eq!(q[16], compx_checksum(&q[..16]));

        let mut resp = [0u8; 17];
        resp[0] = 0x08;
        resp[1] = 0x04;
        resp[6] = 82;
        resp[7] = 1;
        resp[8..10].copy_from_slice(&4100u16.to_be_bytes());
        let power = parse_battery_response(&resp).unwrap();
        let report = power.report().unwrap();
        assert_eq!(report.primary_percentage(), Some(82.0));
        assert_eq!(report.cells[0].charging, ChargingState::Charging);
        assert_eq!(report.cells[0].voltage_mv, Some(4100));
    }
}
