// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Pulsar wireless mouse HID battery fallback driver (VID `0x3710`).
//!
//! A `hid-pulsar` kernel driver (X2 V2, X2H, X2A, Xlite V3) is under review on linux-input as
//! of 2026 and may end up folded into `hid-kysona`; once a kernel binds it, its `power_supply`
//! is read via `sysfs` and this driver is skipped. Until then this userspace driver sends the
//! 17-byte `CMD_STATUS` (`0x08 0x03 ... 0x55`) query the patch uses.

use std::time::Duration;

use crate::error::Error;
use crate::model::{BatteryReport, ChargingState, PowerState, ReadSource, UnavailableReason};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::{HidrawDevice, OutputPath};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver};

/// Pulsar USB Vendor ID.
pub const VENDOR_ID: u16 = 0x3710;

const CMD_HID_REPORT_ID: u8 = 0x08;
const CMD_STATUS: u8 = 0x03;
const CHECKSUM_MAGIC: u8 = 0x55;

/// Vendor driver for Pulsar wireless mice (fallback when `hid-pulsar` is absent).
#[derive(Debug, Default)]
pub struct PulsarDriver;

/// Computes the `hid-pulsar` checksum byte (`0x55 - sum(bytes[..16])`).
#[must_use]
pub fn pulsar_checksum(bytes: &[u8]) -> u8 {
    let sum = bytes.iter().fold(0u8, |acc, &b| acc.wrapping_add(b));
    CHECKSUM_MAGIC.wrapping_sub(sum)
}

/// Builds the 17-byte Pulsar `CMD_STATUS` (`0x08 0x03`) battery query.
#[must_use]
pub fn build_status_query() -> Vec<u8> {
    let mut pkt = vec![0u8; 17];
    pkt[0] = CMD_HID_REPORT_ID;
    pkt[1] = CMD_STATUS;
    pkt[16] = pulsar_checksum(&pkt[..16]);
    pkt
}

/// Parses a 17-byte Pulsar `CMD_STATUS` (`0x08 0x03`) battery response.
///
/// - `resp[6]`: battery percentage (`0..=100`, `0` if mouse is asleep)
/// - `resp[7]`: charging state (`1` = charging, `0` = discharging)
#[must_use]
pub fn parse_status_response(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 8 || resp[0] != CMD_HID_REPORT_ID || resp[1] != CMD_STATUS {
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
    Some(PowerState::Available(BatteryReport::single(
        f32::from(pct),
        charging,
        ReadSource::Vendor("pulsar".into()),
    )))
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for PulsarDriver {
    fn id(&self) -> &'static str {
        "pulsar"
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
                    build_status_query(),
                    OutputPath::Interrupt,
                    Duration::from_millis(250),
                    |r| r.len() >= 8 && r[0] == CMD_HID_REPORT_ID && r[1] == CMD_STATUS,
                )
                .await
            {
                Ok(resp) => parse_status_response(&resp),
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
    fn builds_and_parses_pulsar_status() {
        let q = build_status_query();
        assert_eq!(q.len(), 17);
        assert_eq!(q[0], CMD_HID_REPORT_ID);
        assert_eq!(q[1], CMD_STATUS);
        assert_eq!(q[16], pulsar_checksum(&q[..16]));

        let mut resp = [0u8; 17];
        resp[0] = CMD_HID_REPORT_ID;
        resp[1] = CMD_STATUS;
        resp[6] = 74;
        resp[7] = 0;
        let power = parse_status_response(&resp).unwrap();
        assert_eq!(power.report().unwrap().primary_percentage(), Some(74.0));
    }
}
