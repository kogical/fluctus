// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Glorious wireless mouse HID battery driver (Model O / O- / D / D- / I 2 Wireless).
//!
//! Best-effort implementation based on `mxw` and `glorious-i2-battery`:
//! - Model O / D Wireless (`0x258A` / `0x093A`): 65-byte feature report
//!   `[0x00, 0x00, 0x02, 0x02, 0x83]` battery query.
//! - Model I 2 Wireless (`0x320F`): Input Report `0x06 0xFB <pct>`.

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

/// Glorious / Sino Wealth USB Vendor ID (`0x258A`).
pub const VENDOR_ID_SINOWEALTH: u16 = 0x258A;
/// Glorious / PixArt USB Vendor ID (`0x093A`).
pub const VENDOR_ID_PIXART: u16 = 0x093A;
/// Glorious dedicated USB Vendor ID (`0x320F`, Model I 2 / Model O 2).
pub const VENDOR_ID_GLORIOUS: u16 = 0x320F;

/// Vendor driver for Glorious wireless mice.
#[derive(Debug, Default)]
pub struct GloriousDriver;

/// Builds the 65-byte `mxw` battery query feature report (`[0x00, 0x00, 0x02, 0x02, 0x83]`).
#[must_use]
pub fn build_mxw_query() -> Vec<u8> {
    let mut pkt = vec![0u8; 65];
    pkt[2] = 0x02;
    pkt[3] = 0x02;
    pkt[4] = 0x83;
    pkt
}

/// Parses an `mxw` 65-byte battery feature report response.
///
/// - `resp[6]`: status (`0x00` = awake, `0x01` = asleep, `0x03` = wired/charging)
/// - `resp[8]`: battery percentage (`0..=100`)
#[must_use]
pub fn parse_mxw_response(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 9 || resp[2] != 0x02 || resp[4] != 0x83 {
        return None;
    }
    if resp[6] == 0x01 {
        return Some(PowerState::Unavailable {
            reason: UnavailableReason::DeviceAsleep,
        });
    }
    let pct = resp[8];
    if pct > 100 {
        return None;
    }
    let charging = match resp[6] {
        0x03 => ChargingState::Charging,
        0x00 => ChargingState::Discharging,
        _ => ChargingState::Unknown,
    };
    Some(PowerState::Available(BatteryReport::single(
        f32::from(pct),
        charging,
        ReadSource::Vendor("glorious".into()),
    )))
}

/// Parses a Glorious Model I 2 Wireless broadcast report (`06 FB <pct> <toggle> ...`).
#[must_use]
pub fn parse_i2_report(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 3 || resp[0] != 0x06 || resp[1] != 0xFB {
        return None;
    }
    let pct = resp[2];
    if pct > 100 {
        return None;
    }
    Some(PowerState::Available(BatteryReport::single(
        f32::from(pct),
        ChargingState::Unknown,
        ReadSource::Vendor("glorious".into()),
    )))
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for GloriousDriver {
    fn id(&self) -> &'static str {
        "glorious"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        if info.vendor_id == VENDOR_ID_GLORIOUS {
            return true;
        }
        matches!(info.vendor_id, VENDOR_ID_SINOWEALTH | VENDOR_ID_PIXART)
            && info.name.to_ascii_lowercase().contains("glorious")
    }

    fn read_power<'a>(
        &'a self,
        _info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            match dev.set_feature_report(build_mxw_query()).await {
                Ok(_) => {}
                Err(Error::PermissionDenied { path }) => {
                    return Some(PowerState::Unavailable {
                        reason: UnavailableReason::PermissionDenied { path },
                    });
                }
                Err(_) => return None,
            }
            tokio::time::sleep(Duration::from_millis(50)).await;
            if let Ok(resp) = dev.get_feature_report(vec![0u8; 65]).await
                && let Some(power) = parse_mxw_response(&resp)
            {
                return Some(power);
            }
            None
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_glorious_mxw_and_i2() {
        let mut r = [0u8; 65];
        r[2] = 0x02;
        r[4] = 0x83;
        r[6] = 0x00;
        r[8] = 67;
        let p = parse_mxw_response(&r).unwrap();
        assert_eq!(p.report().unwrap().primary_percentage(), Some(67.0));

        let i2 = [0x06, 0xFB, 89, 0x01, 0x00, 0x00, 0x00, 0x00];
        let p2 = parse_i2_report(&i2).unwrap();
        assert_eq!(p2.report().unwrap().primary_percentage(), Some(89.0));
    }
}
