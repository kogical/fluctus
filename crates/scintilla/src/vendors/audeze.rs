// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Audeze Maxwell wireless headset HID battery driver (VID `0x3329`).
//!
//! Best-effort implementation based on `HeadsetControl`. Audeze Maxwell uses
//! an Airoha-based HID protocol: Output Report `0x06` requests attribute
//! `0x0CD6` (little-endian `D6 0C`) and Input Report `0x07` returns the
//! battery level.

use std::time::Duration;

use crate::error::Error;
use crate::model::{
    BatteryReport, ChargingState, PowerState, ReadSource, UnavailableReason,
};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::HidrawDevice;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver};

/// Audeze USB Vendor ID.
pub const VENDOR_ID: u16 = 0x3329;

/// Vendor driver for Audeze Maxwell wireless headsets.
#[derive(Debug, Default)]
pub struct AudezeDriver;

/// Builds the 62-byte Audeze Maxwell Output Report `0x06` battery query (`0x0CD6`).
#[must_use]
pub fn build_battery_query() -> Vec<u8> {
    let mut pkt = vec![0u8; 62];
    pkt[0] = 0x06; // Output report ID
    pkt[1] = 0x08; // Payload length
    pkt[2] = 0x80; // Command flag
    pkt[3] = 0x05;
    pkt[4] = 0x5A; // Airoha sync
    pkt[5] = 0x04;
    pkt[6] = 0x00;
    pkt[7] = 0x01;
    pkt[8] = 0xD6; // Attribute 0x0CD6 (LE)
    pkt[9] = 0x0C;
    pkt
}

/// Parses an Audeze Maxwell Input Report `0x07` battery response.
#[must_use]
pub fn parse_battery_response(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 11 || resp[0] != 0x07 {
        return None;
    }
    // Locate attribute marker 0xD6 0x0C in the response payload.
    let pos = resp.windows(2).position(|w| w == [0xD6, 0x0C])?;
    let pct = *resp.get(pos + 2)?;
    if pct == 0xFF {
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
        ReadSource::Vendor("audeze".into()),
    )))
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for AudezeDriver {
    fn id(&self) -> &'static str {
        "audeze"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        info.vendor_id == VENDOR_ID
    }

    fn read_power<'a>(
        &'a self,
        _info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            match dev
                .exchange_report(build_battery_query(), 64, Duration::from_millis(300))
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
    fn parses_audeze_maxwell_battery() {
        let mut resp = [0u8; 16];
        resp[0] = 0x07;
        resp[8] = 0xD6;
        resp[9] = 0x0C;
        resp[10] = 91;
        resp[11] = 0;
        let power = parse_battery_response(&resp).unwrap();
        let report = power.report().unwrap();
        assert_eq!(report.primary_percentage(), Some(91.0));
        assert_eq!(report.cells[0].charging, ChargingState::Discharging);
    }
}
