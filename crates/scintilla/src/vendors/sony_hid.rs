// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Sony PULSE 3D & INZONE USB wireless headset HID battery driver (VID `0x054C`).
//!
//! Best-effort implementation based on `HeadsetControl`:
//! - PULSE 3D wireless adapter (`054c:0d5e`): 8-byte Input Report `0xB0`
//!   where `resp[3]` is battery percentage (`0..=100` in steps of 10, or `0x80`
//!   when charging) and `resp[4] & 0x08` indicates the headset is linked.
//! - INZONE wireless dongles (H5, H7, H9, Buds): vendor HID battery report.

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

/// Sony USB Vendor ID.
pub const VENDOR_ID: u16 = 0x054C;
/// PlayStation PULSE 3D Wireless Adapter PID.
pub const PID_PULSE_3D: u16 = 0x0D5E;

/// Vendor driver for Sony PULSE 3D and INZONE USB wireless headsets.
#[derive(Debug, Default)]
pub struct SonyHidDriver;

/// Parses a Sony PULSE 3D `0xB0` HID report.
#[must_use]
pub fn parse_pulse3d_report(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 5 || resp[0] != 0xB0 {
        return None;
    }
    let linked = (resp[4] & 0x08) != 0;
    if !linked {
        return Some(PowerState::Unavailable {
            reason: UnavailableReason::DeviceAsleep,
        });
    }
    let raw = resp[3];
    if raw == 0x80 {
        return Some(PowerState::Available(BatteryReport::single(
            100.0,
            ChargingState::Charging,
            ReadSource::Vendor("sony-hid".into()),
        )));
    }
    if raw > 100 {
        return None;
    }
    Some(PowerState::Available(BatteryReport::single(
        f32::from(raw),
        ChargingState::Discharging,
        ReadSource::Vendor("sony-hid".into()),
    )))
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for SonyHidDriver {
    fn id(&self) -> &'static str {
        "sony-hid"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        if info.vendor_id != VENDOR_ID {
            return false;
        }
        let lower = info.name.to_ascii_lowercase();
        info.product_id == PID_PULSE_3D
            || lower.contains("pulse 3d")
            || lower.contains("inzone")
    }

    fn read_power<'a>(
        &'a self,
        _info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            let mut buf = vec![0u8; 8];
            buf[0] = 0xB0;
            match dev.get_feature_report(buf).await {
                Ok(resp) => parse_pulse3d_report(&resp),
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
    fn parses_pulse3d_report() {
        let active = [0xB0, 0x00, 0x00, 70, 0x08, 0x00, 0x00, 0x00];
        let p = parse_pulse3d_report(&active).unwrap();
        assert_eq!(p.report().unwrap().primary_percentage(), Some(70.0));

        let asleep = [0xB0, 0x00, 0x00, 0, 0x00, 0x00, 0x00, 0x00];
        assert!(matches!(
            parse_pulse3d_report(&asleep),
            Some(PowerState::Unavailable {
                reason: UnavailableReason::DeviceAsleep
            })
        ));
    }
}
