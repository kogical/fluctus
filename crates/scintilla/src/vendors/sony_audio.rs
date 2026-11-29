// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Sony WH-1000XM / WF-1000XM / LinkBuds RFCOMM battery driver.
//!
//! Unlike Sony's PlayStation controllers (which have an official mainline Linux kernel
//! driver), Sony's audio division uses a framed binary protocol over RFCOMM. Framing and
//! commands follow Gadgetbridge (`service/devices/sony/headphones/protocol`):
//!
//! - Frame: `3E <type> <seq> <len:u32 BE> <payload> <checksum> 3C`; bytes `3C`/`3D`/`3E`
//!   inside are escaped as `3D <b & 0xEF>`. The checksum is the 8-bit sum of the unescaped
//!   type..payload bytes.
//! - Types: `0x01` ACK, `0x0C` command. Every command is acknowledged with an ACK whose
//!   sequence number is `1 - seq`; the next command uses the sequence number of the last ACK.
//! - Conversation: init (`00 00` → reply `01 …`), then battery requests.
//! - V1 (XM3/XM4 era): battery `10 <type>` → `11`/`13`; types `00` single, `01` dual, `02` case.
//! - V2 (XM5 era): battery `22 <type>` → `23`/`25`; types `00` single, `09` dual, `0A` case.
//! - Replies: single/case `[_, type, level, charging]`; dual `[_, type, L, Lchg, R, Rchg]`.

use std::time::{Duration, Instant, SystemTime};

use crate::model::{BatteryCell, BatteryReport, CellRole, ChargingState, PowerState, ReadSource};
#[cfg(feature = "bluez")]
use crate::providers::bluez::BluezDeviceSnapshot;
#[cfg(feature = "bluez")]
use crate::vendors::{BluetoothVendorDriver, BoxFuture};

/// Sony Headphones Connect SPP service UUID (protocol V1).
pub const SONY_SPP_UUID: &str = "96cc203e-5068-46ad-b32d-e316f5e069ba";
/// Sony Sound Connect service UUID used by protocol V2 devices.
pub const SONY_SPP_UUID_V2: &str = "956c7b26-d49a-4ba8-b03f-b17d393cb6e2";

const START: u8 = 0x3E;
const END: u8 = 0x3C;
const ESCAPE: u8 = 0x3D;
const ESCAPE_MASK: u8 = 0xEF;
const TYPE_ACK: u8 = 0x01;
const TYPE_COMMAND: u8 = 0x0C;
const TIMEOUT: Duration = Duration::from_millis(3000);

/// Protocol generation.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Version {
    V1,
    V2,
}

/// Battery being asked for.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum BatteryKind {
    Single,
    Dual,
    Case,
}

impl Version {
    fn request_code(self) -> u8 {
        match self {
            Self::V1 => 0x10,
            Self::V2 => 0x22,
        }
    }
    fn is_reply(self, code: u8) -> bool {
        match self {
            Self::V1 => matches!(code, 0x11 | 0x13),
            Self::V2 => matches!(code, 0x23 | 0x25),
        }
    }
    fn type_byte(self, kind: BatteryKind) -> u8 {
        match (self, kind) {
            (_, BatteryKind::Single) => 0x00,
            (Self::V1, BatteryKind::Dual) => 0x01,
            (Self::V1, BatteryKind::Case) => 0x02,
            (Self::V2, BatteryKind::Dual) => 0x09,
            (Self::V2, BatteryKind::Case) => 0x0A,
        }
    }
    fn kind_of(self, byte: u8) -> Option<BatteryKind> {
        match (self, byte) {
            (_, 0x00) => Some(BatteryKind::Single),
            (Self::V1, 0x01) | (Self::V2, 0x09 | 0x01) => Some(BatteryKind::Dual),
            (Self::V1, 0x02) | (Self::V2, 0x0A) => Some(BatteryKind::Case),
            _ => None,
        }
    }
}

/// A decoded frame.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Frame {
    pub kind: u8,
    pub seq: u8,
    pub payload: Vec<u8>,
}

/// Encodes a frame, escaping the body.
#[must_use]
pub fn encode(kind: u8, seq: u8, payload: &[u8]) -> Vec<u8> {
    let mut body = vec![kind, seq];
    body.extend_from_slice(&u32::try_from(payload.len()).unwrap_or(0).to_be_bytes());
    body.extend_from_slice(payload);
    let checksum = body.iter().fold(0u8, |acc, &b| acc.wrapping_add(b));
    body.push(checksum);

    let mut out = vec![START];
    for b in body {
        if matches!(b, START | END | ESCAPE) {
            out.push(ESCAPE);
            out.push(b & ESCAPE_MASK);
        } else {
            out.push(b);
        }
    }
    out.push(END);
    out
}

/// Builds a battery request command frame (kept for API compatibility; V1, sequence 0).
#[must_use]
pub fn build_battery_request(dual: bool) -> Vec<u8> {
    let kind = if dual {
        BatteryKind::Dual
    } else {
        BatteryKind::Single
    };
    encode(
        TYPE_COMMAND,
        0,
        &[Version::V1.request_code(), Version::V1.type_byte(kind)],
    )
}

/// Removes and decodes the first complete frame from `buf`. Malformed frames are dropped.
pub fn take_frame(buf: &mut Vec<u8>) -> Option<Frame> {
    loop {
        let start = buf.iter().position(|&b| b == START)?;
        let end = start + 1 + buf[start + 1..].iter().position(|&b| b == END)?;
        let raw: Vec<u8> = buf[start + 1..end].to_vec();
        buf.drain(..=end);

        let mut body = Vec::with_capacity(raw.len());
        let mut it = raw.into_iter();
        while let Some(b) = it.next() {
            body.push(if b == ESCAPE {
                it.next().unwrap_or(0) | !ESCAPE_MASK
            } else {
                b
            });
        }
        if body.len() < 7 {
            continue;
        }
        let (content, checksum) = body.split_at(body.len() - 1);
        if content.iter().fold(0u8, |acc, &b| acc.wrapping_add(b)) != checksum[0] {
            continue;
        }
        let len = usize::try_from(u32::from_be_bytes([
            content[2], content[3], content[4], content[5],
        ]))
        .ok()?;
        if content.len() != 6 + len {
            continue;
        }
        return Some(Frame {
            kind: content[0],
            seq: content[1],
            payload: content[6..].to_vec(),
        });
    }
}

fn cell(role: CellRole, level: u8, charging: u8) -> Option<BatteryCell> {
    (level <= 100).then(|| BatteryCell {
        role,
        percentage: Some(f32::from(level)),
        coarse: None,
        charging: if charging == 1 {
            ChargingState::Charging
        } else {
            ChargingState::Discharging
        },
        voltage_mv: None,
    })
}

/// Parses a battery reply payload into cells.
#[must_use]
pub fn parse_battery_payload(
    version: Version,
    payload: &[u8],
) -> Option<(BatteryKind, Vec<BatteryCell>)> {
    if payload.len() < 4 || !version.is_reply(payload[0]) {
        return None;
    }
    let kind = version.kind_of(payload[1])?;
    let cells: Vec<BatteryCell> = match kind {
        BatteryKind::Single => cell(CellRole::Primary, payload[2], payload[3])
            .into_iter()
            .collect(),
        BatteryKind::Case => cell(CellRole::Case, payload[2], payload[3])
            .into_iter()
            .collect(),
        BatteryKind::Dual if payload.len() >= 6 => [
            cell(CellRole::Left, payload[2], payload[3]),
            cell(CellRole::Right, payload[4], payload[5]),
        ]
        .into_iter()
        .flatten()
        .collect(),
        BatteryKind::Dual => return None,
    };
    Some((kind, cells))
}

/// Parses a single raw V1 battery reply frame (kept for API compatibility).
#[must_use]
pub fn parse_battery_response(frame: &[u8]) -> Option<BatteryReport> {
    let mut buf = frame.to_vec();
    while let Some(f) = take_frame(&mut buf) {
        if let Some((_, cells)) = parse_battery_payload(Version::V1, &f.payload)
            && !cells.is_empty()
        {
            return Some(report(cells));
        }
    }
    None
}

fn report(cells: Vec<BatteryCell>) -> BatteryReport {
    BatteryReport {
        cells,
        source: ReadSource::Vendor("sony-rfcomm".into()),
        updated_at: SystemTime::now(),
    }
}

/// Runs init + battery requests on a connected socket.
#[cfg(feature = "rfcomm")]
fn converse(
    sock: &mut crate::providers::bt_socket::BtSocket,
    version: Version,
    earbuds: bool,
) -> crate::error::Result<BatteryReport> {
    let deadline = Instant::now() + TIMEOUT;
    let mut buf = Vec::new();
    let mut seq = 0u8;
    let mut cells: Vec<BatteryCell> = Vec::new();
    let mut pending = vec![if earbuds {
        BatteryKind::Dual
    } else {
        BatteryKind::Single
    }];
    if earbuds {
        pending.push(BatteryKind::Case);
    }

    sock.send(&encode(TYPE_COMMAND, seq, &[0x00, 0x00]))?;
    loop {
        let frame = match sock.read_until(deadline, &mut buf, take_frame) {
            Ok(f) => f,
            // Out of time: return what we have (e.g. buds without the case answer).
            Err(e) if cells.is_empty() => return Err(e),
            Err(_) => return Ok(report(cells)),
        };
        if frame.kind == TYPE_ACK {
            seq = frame.seq;
            continue;
        }
        if frame.kind != TYPE_COMMAND {
            continue;
        }
        sock.send(&encode(TYPE_ACK, 1u8.wrapping_sub(frame.seq), &[]))?;
        let code = frame.payload.first().copied();
        let next = if code == Some(0x01) {
            // Init reply: start asking.
            pending.first().copied()
        } else if let Some((kind, mut got)) = parse_battery_payload(version, &frame.payload) {
            if !pending.contains(&kind) {
                continue;
            }
            pending.retain(|k| *k != kind);
            cells.append(&mut got);
            if pending.is_empty() {
                return Ok(report(cells));
            }
            pending.first().copied()
        } else {
            None
        };
        if let Some(kind) = next {
            sock.send(&encode(
                TYPE_COMMAND,
                seq,
                &[version.request_code(), version.type_byte(kind)],
            ))?;
        }
    }
}

/// Vendor driver for Sony WH/WF-1000XM series Bluetooth audio devices.
#[derive(Debug, Default)]
pub struct SonyAudioDriver;

#[cfg(feature = "bluez")]
impl BluetoothVendorDriver for SonyAudioDriver {
    fn id(&self) -> &'static str {
        "sony-rfcomm"
    }

    fn matches(&self, snap: &BluezDeviceSnapshot) -> bool {
        snap.uuids.iter().any(|u| {
            u.eq_ignore_ascii_case(SONY_SPP_UUID) || u.eq_ignore_ascii_case(SONY_SPP_UUID_V2)
        }) || snap.name.contains("WH-1000")
            || snap.name.contains("WF-1000")
    }

    fn read_power<'a>(
        &'a self,
        snap: &'a BluezDeviceSnapshot,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            #[cfg(feature = "rfcomm")]
            {
                use crate::providers::bt_socket::{rfcomm_channel_for, with_rfcomm};
                let earbuds = snap.name.contains("WF-") || snap.name.contains("LinkBuds");
                let mut attempts: Vec<(u8, Version)> = Vec::new();
                for (uuid, version) in [
                    (SONY_SPP_UUID_V2, Version::V2),
                    (SONY_SPP_UUID, Version::V1),
                ] {
                    if let Ok(Some(ch)) =
                        rfcomm_channel_for(snap.mac, uuid, Duration::from_millis(1500)).await
                    {
                        attempts.push((ch, version));
                    }
                }
                if attempts.is_empty() {
                    attempts = vec![(9, Version::V1), (1, Version::V1)];
                }
                for (ch, version) in attempts {
                    if let Ok(report) = with_rfcomm(snap.mac, ch, TIMEOUT, move |sock| {
                        converse(sock, version, earbuds)
                    })
                    .await
                    {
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
    fn escapes_and_round_trips_frames() {
        // A level of 60 % (0x3C) must be escaped, or the frame ends early.
        let frame = encode(TYPE_COMMAND, 1, &[0x11, 0x00, 0x3C, 0x00]);
        assert!(!frame[1..frame.len() - 1].contains(&END));
        let mut buf = frame.clone();
        buf.extend_from_slice(&encode(TYPE_ACK, 0, &[]));
        let decoded = take_frame(&mut buf).unwrap();
        assert_eq!(decoded.payload, vec![0x11, 0x00, 0x3C, 0x00]);
        let ack = take_frame(&mut buf).unwrap();
        assert_eq!(ack.kind, TYPE_ACK);
        assert!(buf.is_empty());
    }

    #[test]
    fn parses_v1_and_v2_battery_payloads() {
        let report =
            parse_battery_response(&encode(TYPE_COMMAND, 0, &[0x11, 0x00, 62, 0x01])).unwrap();
        assert_eq!(report.primary_percentage(), Some(62.0));
        assert_eq!(report.cells[0].charging, ChargingState::Charging);

        let (kind, cells) =
            parse_battery_payload(Version::V2, &[0x23, 0x09, 70, 0, 65, 1]).unwrap();
        assert_eq!(kind, BatteryKind::Dual);
        assert_eq!(cells[0].role, CellRole::Left);
        assert_eq!(cells[1].percentage, Some(65.0));
        let (kind, _) = parse_battery_payload(Version::V2, &[0x25, 0x0A, 40, 0]).unwrap();
        assert_eq!(kind, BatteryKind::Case);
        assert!(parse_battery_payload(Version::V1, &[0x23, 0x00, 40, 0]).is_none());
    }
}
