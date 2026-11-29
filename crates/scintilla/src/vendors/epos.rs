// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! EPOS / Sennheiser wireless headset HID battery driver (VID `0x1395`).
//!
//! Best-effort implementation based on `HeadsetControl` covering EPOS H3PRO
//! Hybrid and Sennheiser GSP 370 / 670 dongles.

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

/// Sennheiser / EPOS USB Vendor ID.
pub const VENDOR_ID: u16 = 0x1395;

/// Vendor driver for EPOS / Sennheiser wireless headsets.
#[derive(Debug, Default)]
pub struct EposDriver;

/// Builds an EPOS H3PRO / GSP battery query (`[0x03, 0x01, 0x04, 0x00]`).
#[must_use]
pub fn build_battery_query() -> Vec<u8> {
    let mut pkt = vec![0u8; 64];
    pkt[0] = 0x03;
    pkt[1] = 0x01;
    pkt[2] = 0x04;
    pkt
}

/// Parses an EPOS / Sennheiser battery response (`[0x03, 0x01, 0x04, pct, charging, ...]`).
#[must_use]
pub fn parse_battery_response(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 5 || resp[0] != 0x03 || resp[2] != 0x04 {
        return None;
    }
    let pct = resp[3];
    if pct == 0xFF {
        return Some(PowerState::Unavailable {
            reason: UnavailableReason::DeviceAsleep,
        });
    }
    if pct > 100 {
        return None;
    }
    let charging = match resp[4] {
        1 => ChargingState::Charging,
        0 => ChargingState::Discharging,
        _ => ChargingState::Unknown,
    };
    Some(PowerState::Available(BatteryReport::single(
        f32::from(pct),
        charging,
        ReadSource::Vendor("epos".into()),
    )))
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for EposDriver {
    fn id(&self) -> &'static str {
        "epos"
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
                .exchange_report(build_battery_query(), 64, Duration::from_millis(250))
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
    fn parses_epos_battery() {
        let resp = [0x03, 0x01, 0x04, 80, 0x00];
        let power = parse_battery_response(&resp).unwrap();
        let report = power.report().unwrap();
        assert_eq!(report.primary_percentage(), Some(80.0));
        assert_eq!(report.cells[0].charging, ChargingState::Discharging);
    }
}
