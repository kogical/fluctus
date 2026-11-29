// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Endgame Gear wireless mouse HID battery driver (XM2we, XM2w 4K, OP1w 4K — VID `0x3367`).
//!
//! Best-effort implementation based on `HaloBattery`. Endgame Gear 2.4 GHz
//! receivers answer a 64-byte vendor HID query (`[0x00, 0x03, 0x01]`) with
//! battery percentage and charging status.

use std::time::Duration;

use crate::error::Error;
use crate::model::{BatteryReport, ChargingState, PowerState, ReadSource, UnavailableReason};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::{HidrawDevice, OutputPath};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver, leading_command};

/// Endgame Gear USB Vendor ID.
pub const VENDOR_ID: u16 = 0x3367;

/// Vendor driver for Endgame Gear wireless mice.
#[derive(Debug, Default)]
pub struct EndgameGearDriver;

/// Builds a 64-byte Endgame Gear battery query (`[0x00, 0x03, 0x01]`).
#[must_use]
pub fn build_battery_query() -> Vec<u8> {
    let mut pkt = vec![0u8; 64];
    pkt[1] = 0x03;
    pkt[2] = 0x01;
    pkt
}

/// Parses an Endgame Gear battery response (`[_, 0x03, 0x01, pct, charging, ...]`).
#[must_use]
pub fn parse_battery_response(resp: &[u8]) -> Option<PowerState> {
    let pos = crate::vendors::leading_command(resp, [0x03, 0x01])?;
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
        ReadSource::Vendor("endgame-gear".into()),
    )))
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for EndgameGearDriver {
    fn id(&self) -> &'static str {
        "endgame-gear"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        info.vendor_id == VENDOR_ID && info.has_vendor_collection()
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
                    |r| leading_command(r, [0x03, 0x01]).is_some(),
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
    fn parses_endgame_gear_battery() {
        let resp = [0x00, 0x03, 0x01, 61, 0x00];
        let power = parse_battery_response(&resp).unwrap();
        let report = power.report().unwrap();
        assert_eq!(report.primary_percentage(), Some(61.0));
        assert_eq!(report.cells[0].charging, ChargingState::Discharging);
    }
}
