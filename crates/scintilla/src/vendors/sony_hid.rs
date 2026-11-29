// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Sony PULSE 3D wireless adapter (`054c:0d5e`).
//!
//! From HeadsetControl (`lib/devices/sony_pulse_3d.hpp`): the dongle has no battery request.
//! It sends the 8-byte input report `0xB0` on interface 3 (usage page `0xFF01`) only when
//! something changes: `[3]` is the level in steps of 10 (`0x80` = charging), `[4]` bit 3 is
//! "headset connected". `scintilla` listens briefly for it; between changes the device stays
//! a connected stub.
//!
//! INZONE headsets use a different framed protocol on Report ID `0x02` with a checksum that is
//! not documented well enough yet, so they are not probed.

use std::time::Duration;

use crate::model::{BatteryReport, ChargingState, PowerState, ReadSource};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::HidrawDevice;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver, asleep, permission_stub};

/// Sony USB Vendor ID.
pub const VENDOR_ID: u16 = 0x054C;
/// PlayStation PULSE 3D Wireless Adapter PID.
pub const PID_PULSE_3D: u16 = 0x0D5E;

const LISTEN: Duration = Duration::from_millis(400);

/// Parses a Sony PULSE 3D `0xB0` input report.
#[must_use]
pub fn parse_pulse3d_report(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 5 || resp[0] != 0xB0 {
        return None;
    }
    if resp[4] & 0x08 == 0 {
        return Some(asleep());
    }
    let raw = resp[3];
    // 0x80 flags charging; while charging the dongle may not report a level at all.
    let (pct, charging) = if raw & 0x80 != 0 {
        (raw & 0x7F, ChargingState::Charging)
    } else {
        (raw, ChargingState::Discharging)
    };
    if pct > 100 {
        return None;
    }
    let mut report = BatteryReport::single(
        f32::from(pct),
        charging,
        ReadSource::Vendor("sony-hid".into()),
    );
    if charging == ChargingState::Charging && pct == 0 {
        report.cells[0].percentage = None;
    }
    Some(PowerState::Available(report))
}

/// Vendor driver for the Sony PULSE 3D wireless adapter.
#[derive(Debug, Default)]
pub struct SonyHidDriver;

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for SonyHidDriver {
    fn id(&self) -> &'static str {
        "sony-hid"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        info.vendor_id == VENDOR_ID
            && info.product_id == PID_PULSE_3D
            && info.has_usage_page(0xFF01)
    }

    fn read_power<'a>(
        &'a self,
        _info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            match dev
                .listen(LISTEN, |r| r.first() == Some(&0xB0) && r.len() >= 5)
                .await
            {
                Ok(resp) => parse_pulse3d_report(&resp),
                Err(err) => permission_stub(&err),
            }
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_pulse3d_report() {
        let active = [0xB0, 0x00, 0x00, 70, 0x08, 0x00, 0x00, 0x00];
        let p = parse_pulse3d_report(&active).unwrap();
        assert_eq!(p.report().unwrap().primary_percentage(), Some(70.0));

        let charging = [0xB0, 0x00, 0x00, 0x80 | 60, 0x08, 0x00, 0x00, 0x00];
        let c = parse_pulse3d_report(&charging).unwrap();
        assert_eq!(
            c.report().unwrap().cells[0].charging,
            ChargingState::Charging
        );

        let asleep = [0xB0, 0x00, 0x00, 0, 0x00, 0x00, 0x00, 0x00];
        assert!(parse_pulse3d_report(&asleep).unwrap().is_stub());
    }
}
