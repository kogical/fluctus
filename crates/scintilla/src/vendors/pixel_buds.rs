// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Google Pixel Buds RFCOMM (Fast Pair Message Stream) battery driver.
//!
//! Best-effort implementation based on Google Fast Pair Message Stream
//! (Group `0x03` Device Information Event, Code `0x03` Battery Updated) as used
//! by `BudsLink` and `kde-headphones`.

use std::time::{Duration, SystemTime};

use crate::model::{BatteryCell, BatteryReport, CellRole, ChargingState, PowerState, ReadSource};
#[cfg(feature = "bluez")]
use crate::providers::bluez::BluezDeviceSnapshot;
#[cfg(feature = "bluez")]
use crate::vendors::{BluetoothVendorDriver, BoxFuture};

/// Fast Pair Message Stream Group: Device Information Event (`0x03`).
const GROUP_DEVICE_INFO: u8 = 0x03;
/// Fast Pair Message Stream Code: Battery Updated (`0x03`).
const CODE_BATTERY_UPDATED: u8 = 0x03;

/// Google Fast Pair Message Stream RFCOMM service UUID.
pub const FAST_PAIR_MESSAGE_STREAM_UUID: &str = "df21fe2c-2515-4fdb-8886-f12c4d67927c";

/// Vendor driver for Google Pixel Buds (and Fast Pair Message Stream earbuds).
#[derive(Debug, Default)]
pub struct PixelBudsDriver;

/// Parses a Google Fast Pair Message Stream Battery Updated packet:
/// `[0x03, 0x03, 0x00, 0x03, left, right, case]`
/// where each component byte has bit 7 = charging, bits 0..7 = percentage (`0..=100`, `0x7F` = unknown).
#[must_use]
pub fn parse_fast_pair_battery_event(data: &[u8]) -> Option<BatteryReport> {
    let pos = data
        .windows(4)
        .position(|w| w == [GROUP_DEVICE_INFO, CODE_BATTERY_UPDATED, 0x00, 0x03])?;
    let payload = data.get(pos + 4..pos + 7)?;

    let mut cells = Vec::new();
    for (role, &raw) in [
        (CellRole::Left, &payload[0]),
        (CellRole::Right, &payload[1]),
        (CellRole::Case, &payload[2]),
    ] {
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
        source: ReadSource::Vendor("pixel-buds".into()),
        updated_at: SystemTime::now(),
    })
}

#[cfg(feature = "bluez")]
impl BluetoothVendorDriver for PixelBudsDriver {
    fn id(&self) -> &'static str {
        "pixel-buds"
    }

    fn matches(&self, snap: &BluezDeviceSnapshot) -> bool {
        snap.name.to_ascii_lowercase().contains("pixel buds")
    }

    fn read_power<'a>(
        &'a self,
        snap: &'a BluezDeviceSnapshot,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            #[cfg(feature = "rfcomm")]
            {
                // The Message Stream pushes model ID, BLE address and battery right after
                // connecting; read until the battery event shows up.
                let report = crate::vendors::rfcomm_query(
                    snap.mac,
                    &[FAST_PAIR_MESSAGE_STREAM_UUID],
                    &[],
                    &[],
                    Duration::from_millis(2000),
                    parse_fast_pair_battery_event,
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
    fn parses_fast_pair_message_stream_battery() {
        let pkt = [0x03, 0x03, 0x00, 0x03, 94, 92, 0x80 | 75];
        let report = parse_fast_pair_battery_event(&pkt).unwrap();
        assert_eq!(report.cells.len(), 3);
        assert_eq!(report.cells[0].percentage, Some(94.0));
        assert_eq!(report.cells[1].percentage, Some(92.0));
        assert_eq!(report.cells[2].percentage, Some(75.0));
        assert_eq!(report.cells[2].charging, ChargingState::Charging);
    }
}
