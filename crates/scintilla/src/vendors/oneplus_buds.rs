// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! OnePlus Buds / OPPO Enco / Realme Buds Bluetooth RFCOMM battery driver.
//!
//! Best-effort implementation based on `QuickBuds` (HeyMelody / Realme Link
//! protocol). Devices communicate over RFCOMM using `0xAA` framed packets with
//! command `0x0401` (battery info) carrying Left, Right, and Case percentages
//! and charging flags.

use std::time::{Duration, SystemTime};

use crate::model::{BatteryCell, BatteryReport, CellRole, ChargingState, PowerState, ReadSource};
#[cfg(feature = "bluez")]
use crate::providers::bluez::BluezDeviceSnapshot;
#[cfg(feature = "bluez")]
use crate::vendors::{BluetoothVendorDriver, BoxFuture};

const FRAME_START: u8 = 0xAA;

/// Vendor driver for OnePlus Buds, OPPO Enco, and Realme Buds.
#[derive(Debug, Default)]
pub struct OnePlusBudsDriver;

/// Builds a HeyMelody RFCOMM battery query frame (`[0xAA, len, 0x00, 0x04, 0x01, 0x00]`).
#[must_use]
pub fn build_battery_request() -> Vec<u8> {
    vec![FRAME_START, 0x04, 0x00, 0x04, 0x01, 0x00]
}

/// Parses a HeyMelody RFCOMM battery response frame.
///
/// Expected layout:
/// `[0xAA, len, 0x00, 0x04, 0x01, count, id0, val0, id1, val1, ...]`
/// where `id` is `0x01` (Left), `0x02` (Right), `0x03` (Case),
/// `val & 0x7F` is percentage (`0..=100`), and `val & 0x80` is charging.
#[must_use]
pub fn parse_battery_response(frame: &[u8]) -> Option<BatteryReport> {
    let pos = frame
        .windows(5)
        .position(|w| w[0] == FRAME_START && w[3] == 0x04 && w[4] == 0x01)?;
    let slice = &frame[pos..];
    if slice.len() < 8 {
        return None;
    }
    let count = usize::from(slice[5]);
    let mut cells = Vec::new();
    for idx in 0..count {
        let off = 6 + idx * 2;
        if off + 1 >= slice.len() {
            break;
        }
        let role = match slice[off] {
            0x01 => CellRole::Left,
            0x02 => CellRole::Right,
            0x03 => CellRole::Case,
            _ => continue,
        };
        let raw = slice[off + 1];
        let pct = raw & 0x7F;
        if pct > 100 {
            continue;
        }
        let charging = if (raw & 0x80) != 0 {
            ChargingState::Charging
        } else {
            ChargingState::Discharging
        };
        cells.push(BatteryCell {
            role,
            percentage: Some(f32::from(pct)),
            coarse: None,
            charging,
            voltage_mv: None,
        });
    }

    if cells.is_empty() {
        return None;
    }

    Some(BatteryReport {
        cells,
        source: ReadSource::Vendor("oneplus-buds".into()),
        updated_at: SystemTime::now(),
    })
}

#[cfg(feature = "bluez")]
impl BluetoothVendorDriver for OnePlusBudsDriver {
    fn id(&self) -> &'static str {
        "oneplus-buds"
    }

    fn matches(&self, snap: &BluezDeviceSnapshot) -> bool {
        let lower = snap.name.to_ascii_lowercase();
        lower.contains("oneplus buds")
            || lower.contains("oppo enco")
            || lower.contains("realme buds")
    }

    fn read_power<'a>(
        &'a self,
        snap: &'a BluezDeviceSnapshot,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            #[cfg(feature = "rfcomm")]
            {
                let report = crate::vendors::rfcomm_query(
                    snap.mac,
                    &[],
                    &[1, 2, 5],
                    &[&build_battery_request()],
                    Duration::from_millis(1500),
                    parse_battery_response,
                )
                .await;
                if let Some(report) = report {
                    return Some(PowerState::Available(report));
                }
            }
            let _ = snap;
            None
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_oneplus_buds_battery() {
        let frame = [
            0xAA,
            0x0A,
            0x00,
            0x04,
            0x01,
            0x03, // header + 3 cells
            0x01,
            80, // Left
            0x02,
            85, // Right
            0x03,
            0x80 | 50, // Case charging
        ];
        let report = parse_battery_response(&frame).unwrap();
        assert_eq!(report.cells.len(), 3);
        assert_eq!(report.cells[0].percentage, Some(80.0));
        assert_eq!(report.cells[1].percentage, Some(85.0));
        assert_eq!(report.cells[2].percentage, Some(50.0));
        assert_eq!(report.cells[2].charging, ChargingState::Charging);
    }
}
