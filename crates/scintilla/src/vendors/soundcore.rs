// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Anker Soundcore Bluetooth RFCOMM battery driver.
//!
//! Best-effort implementation based on `OpenSCQ30`. Soundcore headphones and
//! earbuds exchange framed packets over RFCOMM starting with `08 EE 00 00 00`
//! (host → device) and `09 FF 00 00 01` (device → host), terminated by a
//! wrapping 8-bit sum checksum.

use std::time::{Duration, SystemTime};

use crate::model::{
    BatteryCell, BatteryReport, CellRole, ChargingState, CoarseLevel, PowerState, ReadSource,
};
#[cfg(feature = "bluez")]
use crate::providers::bluez::BluezDeviceSnapshot;
#[cfg(feature = "bluez")]
use crate::vendors::{BluetoothVendorDriver, BoxFuture};

const HOST_HEADER: [u8; 5] = [0x08, 0xEE, 0x00, 0x00, 0x00];
const DEVICE_HEADER: [u8; 5] = [0x09, 0xFF, 0x00, 0x00, 0x01];

/// Vendor driver for Anker Soundcore headphones and earbuds.
#[derive(Debug, Default)]
pub struct SoundcoreDriver;

/// Computes the Soundcore wrapping 8-bit additive checksum over `bytes`.
#[must_use]
pub fn checksum(bytes: &[u8]) -> u8 {
    bytes.iter().fold(0u8, |acc, &b| acc.wrapping_add(b))
}

/// Builds a Soundcore State Update request packet (`cmd = [0x01, 0x01]`).
#[must_use]
pub fn build_state_request() -> Vec<u8> {
    let mut pkt = Vec::with_capacity(10);
    pkt.extend_from_slice(&HOST_HEADER);
    pkt.extend_from_slice(&[0x01, 0x01]); // State Update command
    pkt.extend_from_slice(&10u16.to_le_bytes()); // Total packet length including checksum
    let csum = checksum(&pkt);
    pkt.push(csum);
    pkt
}

/// Parses a Soundcore `09 FF 00 00 01` battery/state response frame.
///
/// Soundcore reports battery levels as `0..=5` discrete steps (20% per step) on
/// older models or `0..=100` percentages on newer firmware.
///
/// Supports both:
/// - Single-battery headphones (`cmd = [0x01, 0x01]`, `payload = [level, charging, ...]`)
/// - Dual-battery TWS earbuds (`cmd = [0x01, 0x01]`, `payload = [host_device, tws_status,
///   left_lvl, right_lvl, left_chg, right_chg, ...]`, as OpenSCQ30 decodes it)
#[must_use]
pub fn parse_state_response(frame: &[u8], is_tws: bool) -> Option<BatteryReport> {
    let pos = frame
        .windows(DEVICE_HEADER.len())
        .position(|w| w == DEVICE_HEADER)?;
    let slice = &frame[pos..];
    if slice.len() < 12 {
        return None;
    }
    let total_len = usize::from(u16::from_le_bytes([slice[7], slice[8]]));
    if total_len < 12 || total_len > slice.len() {
        return None;
    }
    let body = &slice[..total_len - 1];
    let expected_csum = slice[total_len - 1];
    if checksum(body) != expected_csum {
        return None;
    }

    let payload = &slice[9..total_len - 1];
    let mut cells = Vec::new();

    if is_tws && payload.len() >= 6 {
        for (role, lvl, chg) in [
            (CellRole::Left, payload[2], payload[4]),
            (CellRole::Right, payload[3], payload[5]),
        ] {
            if let Some(cell) = decode_cell(role, lvl, chg) {
                cells.push(cell);
            }
        }
    } else if payload.len() >= 2
        && let Some(cell) = decode_cell(CellRole::Primary, payload[0], payload[1])
    {
        cells.push(cell);
    }

    if cells.is_empty() {
        return None;
    }

    Some(BatteryReport {
        cells,
        source: ReadSource::Vendor("soundcore".into()),
        updated_at: SystemTime::now(),
    })
}

fn decode_cell(role: CellRole, raw_level: u8, raw_charging: u8) -> Option<BatteryCell> {
    if raw_level == 0xFF {
        return None;
    }
    let (percentage, coarse) = if raw_level <= 5 {
        let pct = f32::from(raw_level) * 20.0;
        let c = match raw_level {
            0 => CoarseLevel::Critical,
            1 => CoarseLevel::Low,
            2 | 3 => CoarseLevel::Normal,
            4 => CoarseLevel::High,
            _ => CoarseLevel::Full,
        };
        (pct, Some(c))
    } else if raw_level <= 100 {
        (f32::from(raw_level), None)
    } else {
        return None;
    };

    let charging = match raw_charging {
        1 => ChargingState::Charging,
        0 => ChargingState::Discharging,
        _ => ChargingState::Unknown,
    };

    Some(BatteryCell {
        role,
        percentage: Some(percentage),
        coarse,
        charging,
        voltage_mv: None,
    })
}

#[cfg(feature = "bluez")]
impl BluetoothVendorDriver for SoundcoreDriver {
    fn id(&self) -> &'static str {
        "soundcore"
    }

    fn matches(&self, snap: &BluezDeviceSnapshot) -> bool {
        let lower = snap.name.to_ascii_lowercase();
        lower.contains("soundcore") || lower.contains("liberty") || lower.contains("space q")
    }

    fn read_power<'a>(
        &'a self,
        snap: &'a BluezDeviceSnapshot,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            #[cfg(feature = "rfcomm")]
            {
                let lower = snap.name.to_ascii_lowercase();
                let tws = lower.contains("liberty")
                    || lower.contains("a40")
                    || lower.contains("p2")
                    || lower.contains("p3")
                    || lower.contains("p40")
                    || lower.contains("life p")
                    || lower.contains("life a")
                    || lower.contains("sport x");
                let parse: fn(&[u8]) -> Option<BatteryReport> = if tws {
                    |b| parse_state_response(b, true)
                } else {
                    |b| parse_state_response(b, false)
                };
                let report = crate::vendors::rfcomm_query(
                    snap.mac,
                    &[],
                    &[1, 2, 12],
                    &[&build_state_request()],
                    Duration::from_millis(1500),
                    parse,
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
    fn builds_and_parses_soundcore_packets() {
        let req = build_state_request();
        assert_eq!(req.len(), 10);
        assert_eq!(&req[..5], &HOST_HEADER);
        assert_eq!(req[9], checksum(&req[..9]));

        // TWS response: host device, TWS status, then Left=4 (80%), Right=5 (100%),
        // Left not charging, Right charging.
        let mut resp = Vec::new();
        resp.extend_from_slice(&DEVICE_HEADER);
        resp.extend_from_slice(&[0x01, 0x01]);
        resp.extend_from_slice(&16u16.to_le_bytes());
        resp.extend_from_slice(&[0x00, 0x01, 4, 5, 0, 1]);
        resp.push(checksum(&resp));

        let report = parse_state_response(&resp, true).unwrap();
        assert_eq!(report.cells.len(), 2);
        assert_eq!(report.cells[0].percentage, Some(80.0));
        assert_eq!(report.cells[0].charging, ChargingState::Discharging);
        assert_eq!(report.cells[1].percentage, Some(100.0));
        assert_eq!(report.cells[1].charging, ChargingState::Charging);
    }
}
