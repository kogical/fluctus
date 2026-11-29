// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! ASUS ROG / TUF wireless peripheral HID battery driver (VID `0x0B05`).
//!
//! Best-effort implementation covering ASUS ROG wireless mice (Gladius III,
//! Harpe Ace, Keris, Chakram) and keyboards via the `[0x00, 0x12, 0x07]`
//! vendor HID battery query.

use std::time::Duration;

use crate::error::Error;
use crate::model::{BatteryReport, ChargingState, PowerState, ReadSource, UnavailableReason};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::{HidrawDevice, OutputPath};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver, leading_command};

/// ASUS USB Vendor ID.
pub const VENDOR_ID: u16 = 0x0B05;

/// Vendor driver for ASUS ROG / TUF wireless peripherals.
#[derive(Debug, Default)]
pub struct AsusRogDriver;

/// Builds a 65-byte ASUS ROG battery query (`[0x00, 0x12, 0x07]`).
#[must_use]
pub fn build_battery_query() -> Vec<u8> {
    let mut pkt = vec![0u8; 65];
    pkt[1] = 0x12;
    pkt[2] = 0x07;
    pkt
}

/// Parses an ASUS ROG `[0x12, 0x07, ...]` battery response.
///
/// - `resp[3]` (or `resp[4]` if Report ID `0x00` is prepended): charging flag (`1` = charging)
/// - next byte: battery percentage (`0..=100`, or `0..=4` × 25% on older models)
#[must_use]
pub fn parse_battery_response(resp: &[u8]) -> Option<PowerState> {
    let pos = crate::vendors::leading_command(resp, [0x12, 0x07])?;
    let chg_raw = *resp.get(pos + 2)?;
    let pct_raw = *resp.get(pos + 3)?;
    if pct_raw == 0xFF {
        return Some(PowerState::Unavailable {
            reason: UnavailableReason::DeviceAsleep,
        });
    }
    let pct = if pct_raw <= 4 && pct_raw > 0 {
        f32::from(pct_raw) * 25.0
    } else if pct_raw <= 100 {
        f32::from(pct_raw)
    } else {
        return None;
    };
    let charging = match chg_raw {
        1 => ChargingState::Charging,
        0 => ChargingState::Discharging,
        _ => ChargingState::Unknown,
    };
    Some(PowerState::Available(BatteryReport::single(
        pct,
        charging,
        ReadSource::Vendor("asus-rog".into()),
    )))
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for AsusRogDriver {
    fn id(&self) -> &'static str {
        "asus-rog"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        let lower = info.name.to_ascii_lowercase();
        // Only ROG / TUF peripherals; never laptop keyboards (N-KEY) or AURA LED controllers.
        info.vendor_id == VENDOR_ID
            && info.has_vendor_collection()
            && (lower.contains("rog") || lower.contains("tuf"))
            && !lower.contains("aura")
            && !lower.contains("n-key")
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
                    |r| leading_command(r, [0x12, 0x07]).is_some(),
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
    fn parses_asus_rog_battery() {
        let resp = [0x00, 0x12, 0x07, 0x01, 78, 0x00];
        let power = parse_battery_response(&resp).unwrap();
        let report = power.report().unwrap();
        assert_eq!(report.primary_percentage(), Some(78.0));
        assert_eq!(report.cells[0].charging, ChargingState::Charging);
    }
}
