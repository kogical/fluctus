// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! HyperX wireless headset HID battery driver (Kingston `0x0951` / HP `0x03F0`).
//!
//! Best-effort implementation based on `HeadsetControl` covering:
//! - HyperX Cloud III / Cloud Alpha Wireless (`0x0C 0x02 0x03 0x01 0x00 0x06`)
//! - HyperX Cloud II Wireless (`0x06 0xFF 0xBB 0x02`)

use std::time::{Duration, SystemTime};

use crate::error::Error;
use crate::model::{
    BatteryCell, BatteryReport, CellRole, ChargingState, PowerState, ReadSource, UnavailableReason,
};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::HidrawDevice;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver};

/// Kingston / HyperX USB Vendor ID.
pub const VENDOR_ID_KINGSTON: u16 = 0x0951;
/// HP (post-acquisition HyperX) USB Vendor ID.
pub const VENDOR_ID_HP: u16 = 0x03F0;

/// Vendor driver for HyperX wireless headsets.
#[derive(Debug, Default)]
pub struct HyperXDriver;

/// Builds the 64-byte Cloud III / Alpha Wireless battery query (`0x0C 0x02 0x03 0x01 0x00 0x06`).
#[must_use]
pub fn build_cloud3_query() -> Vec<u8> {
    let mut pkt = vec![0u8; 64];
    pkt[0] = 0x0C;
    pkt[1] = 0x02;
    pkt[2] = 0x03;
    pkt[3] = 0x01;
    pkt[4] = 0x00;
    pkt[5] = 0x06;
    pkt
}

/// Builds the 64-byte Cloud II Wireless battery query (`0x06 0xFF 0xBB 0x02`).
#[must_use]
pub fn build_cloud2_query() -> Vec<u8> {
    let mut pkt = vec![0u8; 64];
    pkt[0] = 0x06;
    pkt[1] = 0xFF;
    pkt[2] = 0xBB;
    pkt[3] = 0x02;
    pkt
}

/// Parses a HyperX Cloud III / Alpha Wireless battery response (`0x0C ...`).
///
/// - `resp[6]`: battery percentage (`0..=100`, `0xFF` = charging/unavailable)
/// - `resp[7..=8]`: optional big-endian cell voltage in mV
#[must_use]
pub fn parse_cloud3_response(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 9 || resp[0] != 0x0C || resp[5] != 0x06 {
        return None;
    }
    let pct = resp[6];
    if pct == 0xFF {
        return Some(PowerState::Unavailable {
            reason: UnavailableReason::DeviceAsleep,
        });
    }
    if pct > 100 {
        return None;
    }
    let mv = u16::from_be_bytes([resp[7], resp[8]]);
    let voltage_mv = (2500..=4500).contains(&mv).then_some(u32::from(mv));
    Some(PowerState::Available(BatteryReport {
        cells: vec![BatteryCell {
            role: CellRole::Primary,
            percentage: Some(f32::from(pct)),
            coarse: None,
            charging: ChargingState::Unknown,
            voltage_mv,
        }],
        source: ReadSource::Vendor("hyperx".into()),
        updated_at: SystemTime::now(),
    }))
}

/// Parses a HyperX Cloud II Wireless battery response (`0x06 0xFF 0xBB 0x02 ...`).
///
/// - `resp[7]`: battery percentage (`0..=100`, `0` when headset is off/asleep)
#[must_use]
pub fn parse_cloud2_response(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 8 || resp[0] != 0x06 || resp[1] != 0xFF || resp[2] != 0xBB {
        return None;
    }
    let pct = resp[7];
    if pct == 0 {
        return Some(PowerState::Unavailable {
            reason: UnavailableReason::DeviceAsleep,
        });
    }
    if pct > 100 {
        return None;
    }
    Some(PowerState::Available(BatteryReport::single(
        f32::from(pct),
        ChargingState::Unknown,
        ReadSource::Vendor("hyperx".into()),
    )))
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for HyperXDriver {
    fn id(&self) -> &'static str {
        "hyperx"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        if info.vendor_id == VENDOR_ID_KINGSTON {
            return true;
        }
        info.vendor_id == VENDOR_ID_HP && info.name.to_ascii_lowercase().contains("hyperx")
    }

    fn read_power<'a>(
        &'a self,
        _info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            for (query, is_cloud3) in [(build_cloud3_query(), true), (build_cloud2_query(), false)]
            {
                match dev
                    .exchange_report(query, 64, Duration::from_millis(250))
                    .await
                {
                    Ok(resp) => {
                        let parsed = if is_cloud3 {
                            parse_cloud3_response(&resp)
                        } else {
                            parse_cloud2_response(&resp)
                        };
                        if parsed.is_some() {
                            return parsed;
                        }
                    }
                    Err(Error::PermissionDenied { path }) => {
                        return Some(PowerState::Unavailable {
                            reason: UnavailableReason::PermissionDenied { path },
                        });
                    }
                    Err(_) => continue,
                }
            }
            None
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_hyperx_cloud3_and_cloud2() {
        let mut r3 = [0u8; 16];
        r3[0] = 0x0C;
        r3[5] = 0x06;
        r3[6] = 88;
        r3[7..9].copy_from_slice(&4050u16.to_be_bytes());
        let p3 = parse_cloud3_response(&r3).unwrap();
        let rep = p3.report().unwrap();
        assert_eq!(rep.primary_percentage(), Some(88.0));
        assert_eq!(rep.cells[0].voltage_mv, Some(4050));

        let r2 = [0x06, 0xFF, 0xBB, 0x02, 0x00, 0x00, 0x00, 64];
        let p2 = parse_cloud2_response(&r2).unwrap();
        assert_eq!(p2.report().unwrap().primary_percentage(), Some(64.0));
    }
}
