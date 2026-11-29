// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! SteelSeries Arctis wireless headsets (VID `0x1038`).
//!
//! Protocols and offsets from HeadsetControl (`lib/devices/steelseries_arctis_*.hpp`). Each
//! generation speaks differently, so the driver dispatches on the product ID and never writes
//! to SteelSeries mice or keyboards. Recent kernels are gaining `hid-steelseries` support for
//! these headsets; whenever the kernel registers a `power_supply`, `scintilla` reads that
//! instead and skips this driver.
//!
//! | Family | Request | Level | Status |
//! | --- | --- | --- | --- |
//! | Arctis 7 / Pro (2019) | `06 18` | `[2]` % | none |
//! | Arctis Nova 7 (gen 1) | `00 b0` | `[2]` 0–4 | `[3]`: 0 offline, 1/2 charging |
//! | Arctis Nova 7 (gen 2) | `00 b0` | `[2]` % | `[3]`: 0 offline, 1/2 charging |
//! | Arctis Nova Pro Wireless | `06 b0` (31 bytes) | `[6]` 0–8 | `[15]`: 1 offline, 2 charging |

use std::time::Duration;

use crate::model::{BatteryCell, BatteryReport, CellRole, ChargingState, PowerState, ReadSource};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::{HidrawDevice, OutputPath};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver, asleep, permission_stub};

/// SteelSeries USB Vendor ID.
pub const VENDOR_ID: u16 = 0x1038;

const TIMEOUT: Duration = Duration::from_millis(500);

/// Protocol family of a SteelSeries headset.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Family {
    /// Arctis 7 / Arctis Pro (2019) base stations: `06 18`, direct percentage.
    Arctis7,
    /// Arctis Nova 7 first generation: `00 b0`, level in 0..=4 steps.
    Nova7Discrete,
    /// Arctis Nova 7 second generation: `00 b0`, direct percentage.
    Nova7Percent,
    /// Arctis Nova Pro Wireless: `06 b0`, level in 0..=8 steps.
    NovaPro,
}

/// Protocol family for a SteelSeries product ID, if it is a known wireless headset.
#[must_use]
pub fn family(product_id: u16) -> Option<Family> {
    match product_id {
        0x1260 | 0x12ad | 0x1252 | 0x1280 => Some(Family::Arctis7),
        0x2202 | 0x2206 | 0x220a | 0x223a | 0x227a | 0x22a4 => Some(Family::Nova7Discrete),
        0x22a1 | 0x227e | 0x2258 | 0x229e | 0x22ad | 0x22a9 | 0x22a5 | 0x22a7 => {
            Some(Family::Nova7Percent)
        }
        0x12e0 | 0x12e5 => Some(Family::NovaPro),
        _ => None,
    }
}

/// Request bytes for `family` (the leading byte is the Report ID; `00` means none).
#[must_use]
pub fn build_query(family: Family) -> Vec<u8> {
    match family {
        Family::Arctis7 => vec![0x06, 0x18],
        Family::Nova7Discrete | Family::Nova7Percent => vec![0x00, 0xb0],
        Family::NovaPro => {
            let mut pkt = vec![0u8; 31];
            pkt[0] = 0x06;
            pkt[1] = 0xb0;
            pkt
        }
    }
}

fn cell(pct: f32, charging: ChargingState) -> PowerState {
    PowerState::Available(BatteryReport {
        cells: vec![BatteryCell {
            role: CellRole::Primary,
            percentage: Some(pct.clamp(0.0, 100.0)),
            coarse: None,
            charging,
            voltage_mv: None,
        }],
        source: ReadSource::Vendor("steelseries".into()),
        updated_at: std::time::SystemTime::now(),
    })
}

/// Parses a status reply for `family`.
#[must_use]
pub fn parse_response(family: Family, resp: &[u8]) -> Option<PowerState> {
    match family {
        Family::Arctis7 => {
            let pct = *resp.get(2)?;
            Some(cell(f32::from(pct.min(100)), ChargingState::Unknown))
        }
        Family::Nova7Discrete | Family::Nova7Percent => {
            let status = *resp.get(3)?;
            if status == 0x00 {
                return Some(asleep());
            }
            let raw = resp[2];
            let pct = if family == Family::Nova7Discrete {
                f32::from(raw.min(4)) * 25.0
            } else {
                f32::from(raw.min(100))
            };
            let charging = if matches!(status, 0x01 | 0x02) {
                ChargingState::Charging
            } else {
                ChargingState::Discharging
            };
            Some(cell(pct, charging))
        }
        Family::NovaPro => {
            let status = *resp.get(15)?;
            if status == 0x01 {
                return Some(asleep());
            }
            let pct = f32::from(resp[6].min(8)) * 12.5;
            let charging = if status == 0x02 {
                ChargingState::Charging
            } else {
                ChargingState::Discharging
            };
            Some(cell(pct, charging))
        }
    }
}

fn min_len(family: Family) -> usize {
    match family {
        Family::Arctis7 => 3,
        Family::Nova7Discrete | Family::Nova7Percent => 4,
        Family::NovaPro => 16,
    }
}

/// Vendor driver for SteelSeries wireless headsets.
#[derive(Debug, Default)]
pub struct SteelSeriesDriver;

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for SteelSeriesDriver {
    fn id(&self) -> &'static str {
        "steelseries"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        info.vendor_id == VENDOR_ID
            && family(info.product_id).is_some()
            && info.has_vendor_collection()
    }

    fn read_power<'a>(
        &'a self,
        info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            let family = family(info.product_id)?;
            let need = min_len(family);
            match dev
                .transact(
                    build_query(family),
                    OutputPath::Interrupt,
                    TIMEOUT,
                    move |r| r.len() >= need,
                )
                .await
            {
                Ok(resp) => parse_response(family, &resp),
                Err(err) => permission_stub(&err),
            }
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_each_family() {
        let a = parse_response(Family::Arctis7, &[0x06, 0x18, 92, 0, 0, 0, 0, 0]).unwrap();
        assert_eq!(a.report().unwrap().primary_percentage(), Some(92.0));

        // Nova 7 gen 1: 3 of 4 steps, charging.
        let n = parse_response(Family::Nova7Discrete, &[0xb0, 0x00, 3, 0x01]).unwrap();
        let r = n.report().unwrap();
        assert_eq!(r.primary_percentage(), Some(75.0));
        assert_eq!(r.cells[0].charging, ChargingState::Charging);
        assert!(
            parse_response(Family::Nova7Percent, &[0xb0, 0, 80, 0x00])
                .unwrap()
                .is_stub()
        );

        let mut pro = [0u8; 16];
        pro[6] = 4;
        pro[15] = 0x08;
        let p = parse_response(Family::NovaPro, &pro).unwrap();
        assert_eq!(p.report().unwrap().primary_percentage(), Some(50.0));

        assert_eq!(family(0x1724), None, "mice and keyboards are never probed");
        assert_eq!(build_query(Family::Nova7Discrete), vec![0x00, 0xb0]);
    }
}
