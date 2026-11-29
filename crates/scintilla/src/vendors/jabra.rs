// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Jabra headsets and Link dongles (VID `0x0B0E`) over the GN protocol ("GNP").
//!
//! From HeadsetControl (`lib/devices/protocols/jabra_gnp_protocol.hpp`): 64-byte frames on
//! Report ID `0x05`, `05 <dst> <src> <seq> <type<<6 | len> <cmd> <sub> …`. Battery is a GET
//! (type 1) of command `0x12`, sub `0x02`; the reply carries flags in `[7]` (bit 0 charging)
//! and the level in `[8]`. `dst` is `0x08` for a headset on USB and `0x04` for one behind a
//! Link dongle; both are tried. Verified upstream only on the Evolve2 65 Flex.

use std::time::Duration;

use crate::model::{BatteryReport, ChargingState, PowerState, ReadSource};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::{HidrawDevice, OutputPath};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver, permission_stub};

/// GN Audio / Jabra USB Vendor ID.
pub const VENDOR_ID: u16 = 0x0B0E;

const REPORT_ID: u8 = 0x05;
const CMD_BATTERY: u8 = 0x12;
const SUB_BATTERY: u8 = 0x02;
const TIMEOUT: Duration = Duration::from_millis(500);

/// Builds a GNP battery GET frame addressed to `dst`.
#[must_use]
pub fn build_battery_query(dst: u8, seq: u8) -> Vec<u8> {
    let mut pkt = vec![0u8; 64];
    pkt[0] = REPORT_ID;
    pkt[1] = dst;
    pkt[2] = 0x00; // host
    pkt[3] = seq;
    pkt[4] = (1 << 6) | 6; // GET, 6-byte header
    pkt[5] = CMD_BATTERY;
    pkt[6] = SUB_BATTERY;
    pkt
}

/// Parses a GNP battery reply: flags in `[7]`, level in `[8]`.
#[must_use]
pub fn parse_battery_response(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 9 || resp[0] != REPORT_ID || resp[5] != CMD_BATTERY || resp[6] != SUB_BATTERY {
        return None;
    }
    let pct = resp[8];
    if pct > 100 {
        return None;
    }
    let charging = if resp[7] & 0x01 != 0 {
        ChargingState::Charging
    } else {
        ChargingState::Discharging
    };
    Some(PowerState::Available(BatteryReport::single(
        f32::from(pct),
        charging,
        ReadSource::Vendor("jabra".into()),
    )))
}

/// Vendor driver for Jabra headsets and Link dongles.
#[derive(Debug, Default)]
pub struct JabraDriver;

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for JabraDriver {
    fn id(&self) -> &'static str {
        "jabra"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        info.vendor_id == VENDOR_ID
            && (info.has_collection(0xFF00, 0x01) || info.has_collection(0xFF00, 0x05))
    }

    fn read_power<'a>(
        &'a self,
        _info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            for (seq, dst) in [(1u8, 0x08u8), (2, 0x04)] {
                match dev
                    .transact(
                        build_battery_query(dst, seq),
                        OutputPath::Interrupt,
                        TIMEOUT,
                        move |r| {
                            r.len() >= 9 && r[0] == REPORT_ID && r[3] == seq && r[5] == CMD_BATTERY
                        },
                    )
                    .await
                {
                    Ok(resp) => {
                        if let Some(state) = parse_battery_response(&resp) {
                            return Some(state);
                        }
                    }
                    Err(err) => {
                        if let Some(stub) = permission_stub(&err) {
                            return Some(stub);
                        }
                    }
                }
            }
            None
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn builds_and_parses_gnp_battery() {
        assert_eq!(
            build_battery_query(0x08, 1)[..7],
            [0x05, 0x08, 0x00, 0x01, 0x46, 0x12, 0x02]
        );
        let resp = [0x05, 0x00, 0x08, 0x01, 0x46, 0x12, 0x02, 0x01, 77];
        let report = parse_battery_response(&resp).unwrap();
        let report = report.report().unwrap();
        assert_eq!(report.primary_percentage(), Some(77.0));
        assert_eq!(report.cells[0].charging, ChargingState::Charging);
    }
}
