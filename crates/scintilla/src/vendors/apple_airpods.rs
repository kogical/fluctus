// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Apple AirPods / Beats battery driver (L2CAP AACP + passive BLE Continuity).
//!
//! Apple audio devices ignore standard BLE GATT Battery Service (`0x180F`).
//! This module supports both:
//! 1. **Active L2CAP AACP (PSM `0x1001`)** (based on `LibrePods`) — gives 1%
//!    Left/Right/Case precision while connected without passive BLE scanning.
//! 2. **Passive BLE Continuity advertisements** (Manufacturer ID `0x004C`,
//!    type `0x07`) — fallback reading BlueZ's cached `ManufacturerData` (10% steps).

use std::time::{Duration, SystemTime};

use crate::model::{
    BatteryCell, BatteryReport, CellRole, ChargingState, PowerState, ReadSource,
};
#[cfg(feature = "bluez")]
use crate::providers::bluez::BluezDeviceSnapshot;
#[cfg(feature = "l2cap")]
use crate::providers::l2cap::l2cap_exchange;
#[cfg(feature = "bluez")]
use crate::vendors::{BluetoothVendorDriver, BoxFuture};

/// Apple Bluetooth SIG Company Identifier (`0x004C`).
pub const APPLE_COMPANY_ID: u16 = 0x004C;

/// Apple Accessory Control Protocol (AACP) Classic Bluetooth L2CAP PSM.
pub const AACP_PSM: u16 = 0x1001;

/// AACP handshake packet sent on L2CAP connect.
pub const AACP_HANDSHAKE: &[u8] = &[
    0x00, 0x00, 0x04, 0x00, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
];

/// AACP notification subscription packet (enables battery & status notifications).
pub const AACP_SUBSCRIBE_NOTIFICATIONS: &[u8] =
    &[0x04, 0x00, 0x04, 0x00, 0x0F, 0x00, 0xFF, 0xFF, 0xFF, 0xFF];

const AACP_BATTERY_HEADER: [u8; 6] = [0x04, 0x00, 0x04, 0x00, 0x04, 0x00];

/// Driver for Apple AirPods and Beats (L2CAP AACP with passive BLE Continuity fallback).
#[derive(Debug, Default)]
pub struct AppleAirPodsDriver;

/// Parses an AACP L2CAP battery notification packet (`04 00 04 00 04 00 <count> ...`).
///
/// Each 5-byte component entry after `<count>` is:
/// `[component_id, 0x01, level_pct, status, 0x01]`
/// where:
/// - `component_id`: `0x02` = Right, `0x04` = Left, `0x08` = Case, `0x01` = Single/Headphones
/// - `level_pct`: `0..=100`
/// - `status`: `0x01` = Charging, `0x02` = Discharging, `0x04` = Disconnected
#[must_use]
pub fn parse_aacp_battery_packet(data: &[u8]) -> Option<BatteryReport> {
    let pos = data
        .windows(AACP_BATTERY_HEADER.len())
        .position(|w| w == AACP_BATTERY_HEADER)?;
    let slice = &data[pos + AACP_BATTERY_HEADER.len()..];
    if slice.is_empty() {
        return None;
    }
    let count = usize::from(slice[0]);
    let mut cells = Vec::new();

    for idx in 0..count {
        let off = 1 + idx * 5;
        if off + 4 >= slice.len() {
            break;
        }
        let comp = slice[off];
        let pct = slice[off + 2];
        let status = slice[off + 3];
        if status == 0x04 || pct > 100 {
            continue;
        }
        let role = match comp {
            0x01 => CellRole::Primary,
            0x02 => CellRole::Right,
            0x04 => CellRole::Left,
            0x08 => CellRole::Case,
            _ => continue,
        };
        let charging = match status {
            0x01 => ChargingState::Charging,
            0x02 => ChargingState::Discharging,
            _ => ChargingState::Unknown,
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
        source: ReadSource::Vendor("apple-airpods-aacp".into()),
        updated_at: SystemTime::now(),
    })
}

/// Parses an Apple Proximity Pairing (`0x07`) manufacturer data payload.
///
/// Expected payload (27 bytes starting at type byte `0x07`, length `0x19`):
/// - `data[0] == 0x07`, `data[1] == 0x19`
/// - `data[5]`: status flags (bit 5 indicates left/right swap)
/// - `data[6]`: nibbles for bud 1 (high nibble) and bud 2 (low nibble), each `0..=10` (0xF = unknown)
/// - `data[7]`: low nibble = case level (`0..=10`, 0xF = unknown), high nibble = charging flags
///   (bit 4 = bud 1 charging, bit 5 = bud 2 charging, bit 6 = case charging)
#[must_use]
pub fn parse_continuity_payload(data: &[u8]) -> Option<BatteryReport> {
    if data.len() < 8 || data[0] != 0x07 || data[1] < 0x19 {
        return None;
    }

    let flipped = (data[5] & 0x20) == 0;
    let bud1_raw = (data[6] >> 4) & 0x0F;
    let bud2_raw = data[6] & 0x0F;
    let case_raw = data[7] & 0x0F;
    let chg_flags = (data[7] >> 4) & 0x0F;

    let (left_raw, right_raw, left_chg, right_chg) = if flipped {
        (
            bud2_raw,
            bud1_raw,
            (chg_flags & 0x02) != 0,
            (chg_flags & 0x01) != 0,
        )
    } else {
        (
            bud1_raw,
            bud2_raw,
            (chg_flags & 0x01) != 0,
            (chg_flags & 0x02) != 0,
        )
    };
    let case_chg = (chg_flags & 0x04) != 0;

    let mut cells = Vec::new();
    for (role, raw, is_chg) in [
        (CellRole::Left, left_raw, left_chg),
        (CellRole::Right, right_raw, right_chg),
        (CellRole::Case, case_raw, case_chg),
    ] {
        if raw <= 10 {
            let pct = f32::from(raw) * 10.0;
            cells.push(BatteryCell {
                role,
                percentage: Some(pct),
                coarse: None,
                charging: if is_chg {
                    ChargingState::Charging
                } else {
                    ChargingState::Discharging
                },
                voltage_mv: None,
            });
        }
    }

    if cells.is_empty() {
        return None;
    }

    Some(BatteryReport {
        cells,
        source: ReadSource::Vendor("apple-airpods".into()),
        updated_at: SystemTime::now(),
    })
}

#[cfg(feature = "bluez")]
impl BluetoothVendorDriver for AppleAirPodsDriver {
    fn id(&self) -> &'static str {
        "apple-airpods"
    }

    fn matches(&self, snap: &BluezDeviceSnapshot) -> bool {
        let lower = snap.name.to_ascii_lowercase();
        lower.contains("airpods")
            || lower.contains("beats")
            || snap.manufacturer_data.contains_key(&APPLE_COMPANY_ID)
    }

    fn read_power<'a>(
        &'a self,
        snap: &'a BluezDeviceSnapshot,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            // 1. Prefer active L2CAP AACP for 1% precision while connected.
            #[cfg(feature = "l2cap")]
            {
                let reqs = vec![
                    AACP_HANDSHAKE.to_vec(),
                    AACP_SUBSCRIBE_NOTIFICATIONS.to_vec(),
                ];
                if let Ok(resp) =
                    l2cap_exchange(snap.mac, AACP_PSM, reqs, 256, Duration::from_millis(600)).await
                    && let Some(report) = parse_aacp_battery_packet(&resp)
                {
                    return Some(PowerState::Available(report));
                }
            }

            // 2. Fallback to passive BLE Continuity advertisements (10% steps).
            let payload = snap.manufacturer_data.get(&APPLE_COMPANY_ID)?;
            parse_continuity_payload(payload).map(PowerState::Available)
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_aacp_l2cap_battery_packet() {
        let pkt = [
            0x04, 0x00, 0x04, 0x00, 0x04, 0x00, // AACP battery header
            0x03, // 3 components
            0x04, 0x01, 93, 0x02, 0x01, // Left 93% discharging
            0x02, 0x01, 91, 0x02, 0x01, // Right 91% discharging
            0x08, 0x01, 64, 0x01, 0x01, // Case 64% charging
        ];
        let report = parse_aacp_battery_packet(&pkt).unwrap();
        assert_eq!(report.cells.len(), 3);
        assert_eq!(report.cells[0].role, CellRole::Left);
        assert_eq!(report.cells[0].percentage, Some(93.0));
        assert_eq!(report.cells[1].role, CellRole::Right);
        assert_eq!(report.cells[1].percentage, Some(91.0));
        assert_eq!(report.cells[2].role, CellRole::Case);
        assert_eq!(report.cells[2].percentage, Some(64.0));
        assert_eq!(report.cells[2].charging, ChargingState::Charging);
    }

    #[test]
    fn parses_airpods_continuity_payload() {
        // Not flipped (bit 5 set = 0x20), bud1=9 (90%), bud2=8 (80%), case=6 (60%), case charging (bit 6 = 0x40)
        let data = [
            0x07, 0x19, 0x01, 0x02, 0x20, 0x20, 0x98, 0x46, 0x00, 0x00,
        ];
        let report = parse_continuity_payload(&data).unwrap();
        assert_eq!(report.cells.len(), 3);
        assert_eq!(report.cells[0].role, CellRole::Left);
        assert_eq!(report.cells[0].percentage, Some(90.0));
        assert_eq!(report.cells[1].role, CellRole::Right);
        assert_eq!(report.cells[1].percentage, Some(80.0));
        assert_eq!(report.cells[2].role, CellRole::Case);
        assert_eq!(report.cells[2].percentage, Some(60.0));
        assert_eq!(report.cells[2].charging, ChargingState::Charging);
    }
}
