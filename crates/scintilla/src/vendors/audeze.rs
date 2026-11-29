// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Audeze Maxwell wireless headsets (VID `0x3329`).
//!
//! From HeadsetControl (`lib/devices/audeze_maxwell_device.hpp`): requests go out as output
//! report `0x06` (`06 <len> 80 <message>`), replies are fetched with `GET_REPORT(Input 0x07)`
//! and carry the message from byte 3. The battery key is `D6 0C`:
//!
//! - request message `05 5A 03 00 D6 0C 00`
//! - ack `05 5B 03 00 D6 0C <status>` (non-zero = not available, e.g. headset off)
//! - result `05 5D 05 00 D6 0C 00 00 <percent>`
//!
//! The Maxwell does not report charging over this channel.

use std::time::{Duration, Instant};

use crate::model::{BatteryReport, ChargingState, PowerState, ReadSource};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::HidrawDevice;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver, asleep, permission_stub};

/// Audeze USB Vendor ID.
pub const VENDOR_ID: u16 = 0x3329;
const PIDS: &[u16] = &[0x4b19, 0x4b18, 0x4b1e];
const REPORT_LEN: usize = 62;
const POLL: Duration = Duration::from_millis(50);
const TIMEOUT: Duration = Duration::from_millis(1250);

/// Builds the 62-byte output report `0x06` carrying the battery request.
#[must_use]
pub fn build_battery_query() -> Vec<u8> {
    let msg = [0x05, 0x5A, 0x03, 0x00, 0xD6, 0x0C, 0x00];
    let mut pkt = vec![0u8; REPORT_LEN];
    pkt[0] = 0x06;
    pkt[1] = msg.len() as u8;
    pkt[2] = 0x80;
    pkt[3..3 + msg.len()].copy_from_slice(&msg);
    pkt
}

/// Outcome of one input report `0x07`.
#[derive(Debug, Clone, PartialEq)]
pub enum Reply {
    /// The battery result.
    Level(PowerState),
    /// The headset answered that the value is unavailable (usually: switched off).
    Unavailable,
    /// Not (yet) the battery reply.
    Pending,
}

/// Parses an input report `0x07` (message from byte 3).
#[must_use]
pub fn parse_report(resp: &[u8]) -> Reply {
    let Some(msg) = resp.get(3..).filter(|_| resp.first() == Some(&0x07)) else {
        return Reply::Pending;
    };
    if msg.len() >= 7 && msg[..2] == [0x05, 0x5B] && msg[4..6] == [0xD6, 0x0C] && msg[6] != 0 {
        return Reply::Unavailable;
    }
    if msg.len() >= 9 && msg[..2] == [0x05, 0x5D] && msg[4..6] == [0xD6, 0x0C] {
        return Reply::Level(PowerState::Available(BatteryReport::single(
            f32::from(msg[8].min(100)),
            ChargingState::Unknown,
            ReadSource::Vendor("audeze".into()),
        )));
    }
    Reply::Pending
}

/// Vendor driver for Audeze Maxwell wireless headsets.
#[derive(Debug, Default)]
pub struct AudezeDriver;

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for AudezeDriver {
    fn id(&self) -> &'static str {
        "audeze"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        info.vendor_id == VENDOR_ID
            && PIDS.contains(&info.product_id)
            && info.has_vendor_collection()
    }

    fn read_power<'a>(
        &'a self,
        _info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            // Output report via write(2); the kernel uses SET_REPORT when there is no OUT pipe.
            if let Err(err) = dev.write_report(build_battery_query()).await {
                return permission_stub(&err);
            }
            let deadline = Instant::now() + TIMEOUT;
            while Instant::now() < deadline {
                let mut buf = vec![0u8; REPORT_LEN];
                buf[0] = 0x07;
                match dev.get_input_report(buf).await {
                    Ok(resp) => match parse_report(&resp) {
                        Reply::Level(state) => return Some(state),
                        Reply::Unavailable => return Some(asleep()),
                        Reply::Pending => {}
                    },
                    Err(err) => return permission_stub(&err),
                }
                tokio::time::sleep(POLL).await;
            }
            // HeadsetControl: no answer means the headset is switched off.
            Some(asleep())
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn builds_and_parses_maxwell_battery() {
        let q = build_battery_query();
        assert_eq!(
            q[..10],
            [0x06, 0x07, 0x80, 0x05, 0x5A, 0x03, 0x00, 0xD6, 0x0C, 0x00]
        );

        let mut ack = vec![0x07, 0x07, 0x80, 0x05, 0x5B, 0x03, 0x00, 0xD6, 0x0C, 0x00];
        assert_eq!(
            parse_report(&ack),
            Reply::Pending,
            "a zero-status ack is not the result"
        );
        ack[9] = 0x01;
        assert_eq!(parse_report(&ack), Reply::Unavailable);

        let result = [
            0x07, 0x09, 0x80, 0x05, 0x5D, 0x05, 0x00, 0xD6, 0x0C, 0x00, 0x00, 91,
        ];
        let Reply::Level(state) = parse_report(&result) else {
            panic!()
        };
        assert_eq!(state.report().unwrap().primary_percentage(), Some(91.0));
    }
}
