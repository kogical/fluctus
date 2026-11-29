// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Samsung Galaxy Buds RFCOMM/SPP binary protocol driver.
//!
//! Based on `GalaxyBudsClient`. Galaxy Buds expose Left/Right/Case battery inside
//! `MSG_ID_EXTENDED_STATUS_UPDATED` (`0x61`) frames over RFCOMM, which they push right after
//! the SPP connection opens. The channel is resolved via SDP from the service UUID.

use std::time::{Duration, SystemTime};

use crate::model::{BatteryCell, BatteryReport, CellRole, ChargingState, PowerState, ReadSource};
#[cfg(feature = "bluez")]
use crate::providers::bluez::BluezDeviceSnapshot;
#[cfg(feature = "bluez")]
use crate::vendors::{BluetoothVendorDriver, BoxFuture};

/// Galaxy Buds+ and newer SPP service UUID (GalaxyBudsClient).
pub const SAMSUNG_BUDS_SPP_UUID: &str = "2e73a4ad-332d-41fc-90e2-16bef06523f2";
/// Original Galaxy Buds (2019) SPP service UUID.
pub const SAMSUNG_BUDS_LEGACY_SPP_UUID: &str = "00001102-0000-1000-8000-00805f9b34fd";

const SOM: u8 = 0xFD;
const EOM: u8 = 0xDD;
const SOM_LEGACY: u8 = 0xFE;
const EOM_LEGACY: u8 = 0xEE;
const MSG_EXTENDED_STATUS_UPDATED: u8 = 0x61;
const TIMEOUT: Duration = Duration::from_millis(2500);

/// Vendor driver for Samsung Galaxy Buds.
#[derive(Debug, Default)]
pub struct SamsungBudsDriver;

/// A decoded Galaxy Buds message.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Message {
    pub id: u8,
    pub payload: Vec<u8>,
    pub legacy: bool,
}

/// Removes and returns the first complete message from `buf`, using the length field (the
/// payload or CRC may contain the end marker byte).
///
/// - Buds+ and newer: `FD <hdr:u16 LE, size in bits 0..=9> <id> <payload> <crc:2> DD`, where
///   size counts id + payload + CRC.
/// - Original Buds: `FE <type> <size> <id> <payload> <crc:2> EE`, same size semantics.
pub fn take_message(buf: &mut Vec<u8>) -> Option<Message> {
    loop {
        let start = buf.iter().position(|&b| b == SOM || b == SOM_LEGACY)?;
        buf.drain(..start);
        let legacy = buf[0] == SOM_LEGACY;
        if buf.len() < 4 {
            return None;
        }
        let size = if legacy {
            usize::from(buf[2])
        } else {
            usize::from(u16::from_le_bytes([buf[1], buf[2]]) & 0x03FF)
        };
        let total = 3 + size + 1;
        if size < 3 {
            buf.drain(..1);
            continue;
        }
        if buf.len() < total {
            return None;
        }
        if buf[total - 1] != if legacy { EOM_LEGACY } else { EOM } {
            // Not a real frame start; resync on the next marker.
            buf.drain(..1);
            continue;
        }
        let id = buf[3];
        let payload = buf[4..3 + size - 2].to_vec();
        buf.drain(..total);
        return Some(Message {
            id,
            payload,
            legacy,
        });
    }
}

/// Parses an extended status (`0x61`) payload. GalaxyBudsClient's
/// `ExtendedStatusUpdateDecoder`: `[0]` revision, `[1]` ear type, `[2]` left, `[3]` right;
/// Buds+ and newer add the case at `[7]`.
#[must_use]
pub fn parse_extended_status(payload: &[u8], legacy: bool) -> Option<BatteryReport> {
    if payload.len() < 4 {
        return None;
    }
    let mut parts = vec![(CellRole::Left, payload[2]), (CellRole::Right, payload[3])];
    if !legacy && let Some(&case) = payload.get(7) {
        parts.push((CellRole::Case, case));
    }
    let cells: Vec<BatteryCell> = parts
        .into_iter()
        .filter(|(_, raw)| (1..=100).contains(raw))
        .map(|(role, raw)| BatteryCell {
            role,
            percentage: Some(f32::from(raw)),
            coarse: None,
            charging: ChargingState::Unknown,
            voltage_mv: None,
        })
        .collect();
    (!cells.is_empty()).then(|| BatteryReport {
        cells,
        source: ReadSource::Vendor("samsung-buds".into()),
        updated_at: SystemTime::now(),
    })
}

/// Parses the first `0x61` extended status frame found in `frame`.
#[must_use]
pub fn parse_extended_status_frame(frame: &[u8]) -> Option<BatteryReport> {
    let mut buf = frame.to_vec();
    while let Some(msg) = take_message(&mut buf) {
        if msg.id == MSG_EXTENDED_STATUS_UPDATED {
            return parse_extended_status(&msg.payload, msg.legacy);
        }
    }
    None
}

#[cfg(feature = "bluez")]
impl BluetoothVendorDriver for SamsungBudsDriver {
    fn id(&self) -> &'static str {
        "samsung-buds"
    }

    fn matches(&self, snap: &BluezDeviceSnapshot) -> bool {
        snap.name.to_ascii_lowercase().contains("galaxy buds")
            || snap
                .uuids
                .iter()
                .any(|u| u.eq_ignore_ascii_case(SAMSUNG_BUDS_SPP_UUID))
    }

    fn read_power<'a>(
        &'a self,
        snap: &'a BluezDeviceSnapshot,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            #[cfg(feature = "rfcomm")]
            {
                use crate::providers::bt_socket::{candidate_channels, with_rfcomm};
                let channels = candidate_channels(
                    snap.mac,
                    &[SAMSUNG_BUDS_SPP_UUID, SAMSUNG_BUDS_LEGACY_SPP_UUID],
                    &[],
                )
                .await;
                // The buds push `0x61` (among other messages) right after the SPP connection opens.
                for ch in channels {
                    let result = with_rfcomm(snap.mac, ch, TIMEOUT, |sock| {
                        let mut buf = Vec::new();
                        sock.read_until(std::time::Instant::now() + TIMEOUT, &mut buf, |b| {
                            while let Some(msg) = take_message(b) {
                                if msg.id == MSG_EXTENDED_STATUS_UPDATED {
                                    return Some(parse_extended_status(&msg.payload, msg.legacy));
                                }
                            }
                            None
                        })
                    })
                    .await;
                    if let Ok(Some(report)) = result {
                        return Some(PowerState::Available(report));
                    }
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
    fn parses_galaxy_buds_extended_status() {
        // FD <size=11> 61 [rev, ear type, L=88, R=84, coupled, main, placement, case=70] <crc> DD.
        // The CRC contains 0xDD, which must not end the frame early.
        let mut stream = vec![0x00, 0x13];
        stream.extend_from_slice(&[
            SOM, 0x0B, 0x00, 0x61, 0x02, 0x01, 88, 84, 1, 0, 0x11, 70, 0xDD, 0x10, EOM,
        ]);
        let report = parse_extended_status_frame(&stream).unwrap();
        assert_eq!(report.cells.len(), 3);
        assert_eq!(report.cells[0].percentage, Some(88.0));
        assert_eq!(report.cells[1].percentage, Some(84.0));
        assert_eq!(report.cells[2].role, CellRole::Case);
        assert_eq!(report.cells[2].percentage, Some(70.0));
    }

    #[test]
    fn legacy_buds_have_no_case() {
        let frame = [
            SOM_LEGACY, 0x00, 0x0B, 0x61, 0x01, 0x00, 60, 61, 1, 0, 0x11, 99, 0x00, 0x00,
            EOM_LEGACY,
        ];
        let report = parse_extended_status_frame(&frame).unwrap();
        assert_eq!(report.cells.len(), 2);
    }
}
