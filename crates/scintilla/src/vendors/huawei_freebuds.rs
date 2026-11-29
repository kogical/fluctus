// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Huawei FreeBuds Bluetooth RFCOMM/SPP battery driver.
//!
//! Best-effort implementation based on `OpenFreebuds` / `freebuds-client`.
//! Huawei FreeBuds communicate over RFCOMM (commonly channel 16) using `0x5A`
//! framed TLV packets with CRC-16/XMODEM checksums and command `(0x01, 0x08)`
//! for multi-cell battery telemetry.

use std::time::{Duration, SystemTime};

use crate::model::{BatteryCell, BatteryReport, CellRole, ChargingState, PowerState, ReadSource};
#[cfg(feature = "bluez")]
use crate::providers::bluez::BluezDeviceSnapshot;
#[cfg(feature = "bluez")]
use crate::vendors::{BluetoothVendorDriver, BoxFuture};

const MAGIC: u8 = 0x5A;
const SVC_DEVICE_INFO: u8 = 0x01;
const CMD_BATTERY: u8 = 0x08;

/// Vendor driver for Huawei FreeBuds.
#[derive(Debug, Default)]
pub struct HuaweiFreeBudsDriver;

/// Computes CRC-16/XMODEM (poly `0x1021`, init `0x0000`).
#[must_use]
pub fn crc16_xmodem(data: &[u8]) -> u16 {
    let mut crc: u16 = 0x0000;
    for &byte in data {
        crc ^= u16::from(byte) << 8;
        for _ in 0..8 {
            if (crc & 0x8000) != 0 {
                crc = (crc << 1) ^ 0x1021;
            } else {
                crc <<= 1;
            }
        }
    }
    crc
}

/// Builds a Huawei FreeBuds `(0x01, 0x08)` battery read frame asking for TLV params 1-3
/// (OpenFreebuds' `read_rq`: each requested param is sent with an empty value).
#[must_use]
pub fn build_battery_request() -> Vec<u8> {
    let body = [
        SVC_DEVICE_INFO,
        CMD_BATTERY,
        0x01,
        0x00,
        0x02,
        0x00,
        0x03,
        0x00,
    ];
    let len = u16::try_from(body.len() + 1).unwrap_or(0).to_be_bytes();
    let mut pkt = vec![MAGIC, len[0], len[1], 0x00];
    pkt.extend_from_slice(&body);
    let crc = crc16_xmodem(&pkt);
    pkt.extend_from_slice(&crc.to_be_bytes());
    pkt
}

/// Parses a Huawei FreeBuds `(0x01, 0x08)` battery TLV response frame.
///
/// TLV tags inside payload:
/// - `0x01`: global battery percentage (1 byte)
/// - `0x02`: `[left, right, case]` percentages (`0..=100`, `0xFF` = unknown)
/// - `0x03`: `[left_chg, right_chg, case_chg]` charging flags (`1` = charging)
#[must_use]
pub fn parse_battery_response(frame: &[u8]) -> Option<BatteryReport> {
    let pos = frame.iter().position(|&b| b == MAGIC)?;
    let slice = &frame[pos..];
    if slice.len() < 8 {
        return None;
    }
    let body_len = usize::from(u16::from_be_bytes([slice[1], slice[2]]));
    let total_len = 3 + body_len + 2;
    if body_len < 3 || total_len > slice.len() {
        return None;
    }
    if slice[4] != SVC_DEVICE_INFO || slice[5] != CMD_BATTERY {
        return None;
    }
    let crc = u16::from_be_bytes([slice[total_len - 2], slice[total_len - 1]]);
    if crc16_xmodem(&slice[..total_len - 2]) != crc {
        return None;
    }

    let mut tlv = &slice[6..3 + body_len];
    let mut global_pct: Option<u8> = None;
    let mut per_cell: Option<[u8; 3]> = None;
    let mut chg_flags: [u8; 3] = [0; 3];

    while tlv.len() >= 2 {
        let tag = tlv[0];
        let len = usize::from(tlv[1]);
        if tlv.len() < 2 + len {
            break;
        }
        let val = &tlv[2..2 + len];
        match tag {
            0x01 if !val.is_empty() => global_pct = Some(val[0]),
            0x02 if val.len() >= 3 => per_cell = Some([val[0], val[1], val[2]]),
            0x03 if val.len() >= 3 => chg_flags = [val[0], val[1], val[2]],
            _ => {}
        }
        tlv = &tlv[2 + len..];
    }

    let mut cells = Vec::new();
    if let Some([left, right, case]) = per_cell {
        for (role, pct, chg) in [
            (CellRole::Left, left, chg_flags[0]),
            (CellRole::Right, right, chg_flags[1]),
            (CellRole::Case, case, chg_flags[2]),
        ] {
            if pct <= 100 {
                cells.push(BatteryCell {
                    role,
                    percentage: Some(f32::from(pct)),
                    coarse: None,
                    charging: if chg == 1 {
                        ChargingState::Charging
                    } else {
                        ChargingState::Discharging
                    },
                    voltage_mv: None,
                });
            }
        }
    } else if let Some(pct) = global_pct
        && pct <= 100
    {
        cells.push(BatteryCell::primary(f32::from(pct), ChargingState::Unknown));
    }

    if cells.is_empty() {
        return None;
    }

    Some(BatteryReport {
        cells,
        source: ReadSource::Vendor("huawei-freebuds".into()),
        updated_at: SystemTime::now(),
    })
}

#[cfg(feature = "bluez")]
impl BluetoothVendorDriver for HuaweiFreeBudsDriver {
    fn id(&self) -> &'static str {
        "huawei-freebuds"
    }

    fn matches(&self, snap: &BluezDeviceSnapshot) -> bool {
        let lower = snap.name.to_ascii_lowercase();
        lower.contains("freebuds") || lower.contains("freeclip")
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
                    &[16, 1, 15],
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
    fn builds_and_parses_freebuds_battery() {
        let req = build_battery_request();
        // 5A <len=9> 00 01 08 01 00 02 00 03 00 <crc>
        assert_eq!(req.len(), 14);
        assert_eq!(req[..4], [MAGIC, 0x00, 0x09, 0x00]);
        let crc = u16::from_be_bytes([req[12], req[13]]);
        assert_eq!(crc, crc16_xmodem(&req[..12]));

        // TLV payload: tag 0x02 len 3 [95, 90, 70], tag 0x03 len 3 [0, 0, 1]
        let payload = [0x02, 0x03, 95, 90, 70, 0x03, 0x03, 0, 0, 1];
        let body_len = (3 + payload.len()) as u16;
        let mut frame = vec![MAGIC];
        frame.extend_from_slice(&body_len.to_be_bytes());
        frame.extend_from_slice(&[0x00, SVC_DEVICE_INFO, CMD_BATTERY]);
        frame.extend_from_slice(&payload);
        let crc = crc16_xmodem(&frame);
        frame.extend_from_slice(&crc.to_be_bytes());

        let mut corrupted = frame.clone();
        corrupted[7] ^= 0x01;
        assert!(
            parse_battery_response(&corrupted).is_none(),
            "CRC is checked"
        );

        let report = parse_battery_response(&frame).unwrap();
        assert_eq!(report.cells.len(), 3);
        assert_eq!(report.cells[0].percentage, Some(95.0));
        assert_eq!(report.cells[1].percentage, Some(90.0));
        assert_eq!(report.cells[2].percentage, Some(70.0));
        assert_eq!(report.cells[2].charging, ChargingState::Charging);
    }
}
