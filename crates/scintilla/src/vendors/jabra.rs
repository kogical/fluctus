// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Jabra Link 370 / 380 / 390 USB dongle HID battery driver (VID `0x0B0E`).
//!
//! Best-effort implementation based on `HeadsetControl` and the Jabra GN HID
//! protocol over vendor Usage Page `0xFF00`.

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

/// GN Audio / Jabra USB Vendor ID.
pub const VENDOR_ID: u16 = 0x0B0E;

/// Vendor driver for Jabra USB dongles and headsets.
#[derive(Debug, Default)]
pub struct JabraDriver;

/// Builds a Jabra GN HID battery status query packet (`Report ID 0x05`).
#[must_use]
pub fn build_battery_query() -> Vec<u8> {
    let mut pkt = vec![0u8; 64];
    pkt[0] = 0x05; // GN transport report ID
    pkt[1] = 0x00;
    pkt[2] = 0x01; // Read
    pkt[3] = 0x02; // Battery command group
    pkt[4] = 0x00; // Battery status
    pkt
}

/// Parses a Jabra GN HID battery response frame.
///
/// Expected layout: `[0x05, ..., group=0x02, cmd=0x00, pct, charging_flag, ...]`.
#[must_use]
pub fn parse_battery_response(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 7 || resp[0] != 0x05 || resp[3] != 0x02 {
        return None;
    }
    let pct = resp[5];
    if pct == 0xFF {
        return Some(PowerState::Unavailable {
            reason: UnavailableReason::DeviceAsleep,
        });
    }
    if pct > 100 {
        return None;
    }
    let charging = match resp[6] {
        1 => ChargingState::Charging,
        0 => ChargingState::Discharging,
        _ => ChargingState::Unknown,
    };
    Some(PowerState::Available(BatteryReport::single(
        f32::from(pct),
        charging,
        ReadSource::Vendor("jabra".into()),
    )))
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for JabraDriver {
    fn id(&self) -> &'static str {
        "jabra"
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
    fn parses_jabra_gn_battery() {
        let resp = [0x05, 0x00, 0x01, 0x02, 0x00, 77, 1, 0x00];
        let power = parse_battery_response(&resp).unwrap();
        let report = power.report().unwrap();
        assert_eq!(report.primary_percentage(), Some(77.0));
        assert_eq!(report.cells[0].charging, ChargingState::Charging);
    }
}
