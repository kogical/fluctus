// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Nothing Ear / CMF Buds Bluetooth RFCOMM battery driver.
//!
//! Best-effort implementation based on `nothing-ear` and `BudsLink`. Nothing
//! audio devices use `0x55 0x60 0x01` framed RFCOMM packets with a CRC-16/MODBUS
//! trailer and command `0xC007` (little-endian `[0x07, 0xC0]`) to read Left,
//! Right, and Case battery levels.

use std::time::{Duration, SystemTime};

use crate::model::{BatteryCell, BatteryReport, CellRole, ChargingState, PowerState, ReadSource};
#[cfg(feature = "bluez")]
use crate::providers::bluez::BluezDeviceSnapshot;
#[cfg(feature = "bluez")]
use crate::vendors::{BluetoothVendorDriver, BoxFuture};

const FRAME_MAGIC: [u8; 3] = [0x55, 0x60, 0x01];
const CMD_GET_BATTERY: [u8; 2] = [0x07, 0xC0];
const CMD_BATTERY_RESP: [u8; 2] = [0x07, 0x40];

/// Nothing's companion-app RFCOMM service UUID.
pub const NOTHING_SPP_UUID: &str = "aeac4a03-dff5-498f-843a-34487cf133eb";

/// Vendor driver for Nothing Ear and CMF Buds.
#[derive(Debug, Default)]
pub struct NothingEarDriver;

/// Computes CRC-16/MODBUS (poly `0xA001`, init `0xFFFF`).
#[must_use]
pub fn crc16_modbus(data: &[u8]) -> u16 {
    let mut crc: u16 = 0xFFFF;
    for &byte in data {
        crc ^= u16::from(byte);
        for _ in 0..8 {
            if (crc & 1) != 0 {
                crc = (crc >> 1) ^ 0xA001;
            } else {
                crc >>= 1;
            }
        }
    }
    crc
}

/// Builds a Nothing Ear RFCOMM battery request packet.
#[must_use]
pub fn build_battery_request(seq: u8) -> Vec<u8> {
    let mut pkt = vec![
        FRAME_MAGIC[0],
        FRAME_MAGIC[1],
        FRAME_MAGIC[2],
        CMD_GET_BATTERY[0],
        CMD_GET_BATTERY[1],
        0x00, // payload length
        0x00,
        seq,
    ];
    let crc = crc16_modbus(&pkt);
    pkt.extend_from_slice(&crc.to_le_bytes());
    pkt
}

/// Parses a Nothing Ear RFCOMM battery response frame.
///
/// Payload layout after the 8-byte header (`55 60 01 <cmd:2> <len:1> 00 <seq>`):
/// - `payload[0]`: number of connected device entries
/// - Each subsequent 2-byte entry: `(device_id, level_byte)` where:
///   - `device_id`: `0x02` = Left, `0x03` = Right, `0x04` = Case
///   - `level_byte & 0x7F`: percentage `0..=100`
///   - `level_byte & 0x80`: charging flag
#[must_use]
pub fn parse_battery_response(frame: &[u8]) -> Option<BatteryReport> {
    let pos = frame
        .windows(FRAME_MAGIC.len())
        .position(|w| w == FRAME_MAGIC)?;
    let slice = &frame[pos..];
    if slice.len() < 11 {
        return None;
    }
    let cmd = [slice[3], slice[4]];
    if cmd != CMD_BATTERY_RESP && cmd != CMD_GET_BATTERY {
        return None;
    }
    let payload_len = usize::from(slice[5]);
    if slice.len() < 8 + payload_len + 2 || payload_len < 3 {
        return None;
    }
    let payload = &slice[8..8 + payload_len];
    let count = usize::from(payload[0]);
    let mut cells = Vec::new();
    for idx in 0..count {
        let off = 1 + idx * 2;
        if off + 1 >= payload.len() {
            break;
        }
        let role = match payload[off] {
            0x02 => CellRole::Left,
            0x03 => CellRole::Right,
            0x04 => CellRole::Case,
            _ => continue,
        };
        let raw = payload[off + 1];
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
        source: ReadSource::Vendor("nothing-ear".into()),
        updated_at: SystemTime::now(),
    })
}

#[cfg(feature = "bluez")]
impl BluetoothVendorDriver for NothingEarDriver {
    fn id(&self) -> &'static str {
        "nothing-ear"
    }

    fn matches(&self, snap: &BluezDeviceSnapshot) -> bool {
        let lower = snap.name.to_ascii_lowercase();
        lower.contains("nothing ear") || lower.contains("cmf buds") || lower.starts_with("ear (")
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
                    &[NOTHING_SPP_UUID],
                    &[15, 1, 2],
                    &[&build_battery_request(1)],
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
    fn builds_and_parses_nothing_ear_battery() {
        let req = build_battery_request(1);
        assert_eq!(req.len(), 10);
        assert_eq!(&req[..3], &FRAME_MAGIC);

        let mut resp = vec![
            0x55,
            0x60,
            0x01,
            0x07,
            0x40,
            0x07,
            0x00,
            0x01, // header
            0x03, // 3 cells
            0x02,
            90, // Left 90% discharging
            0x03,
            85, // Right 85% discharging
            0x04,
            0x80 | 60, // Case 60% charging
        ];
        let crc = crc16_modbus(&resp);
        resp.extend_from_slice(&crc.to_le_bytes());

        let report = parse_battery_response(&resp).unwrap();
        assert_eq!(report.cells.len(), 3);
        assert_eq!(report.cells[0].percentage, Some(90.0));
        assert_eq!(report.cells[1].percentage, Some(85.0));
        assert_eq!(report.cells[2].percentage, Some(60.0));
        assert_eq!(report.cells[2].charging, ChargingState::Charging);
    }
}
