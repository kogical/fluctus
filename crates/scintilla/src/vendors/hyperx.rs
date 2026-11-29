// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! HyperX wireless headsets (HP VID `0x03F0` since the acquisition).
//!
//! From HeadsetControl (`lib/devices/hyperx_cloud_alpha_wireless.hpp`,
//! `hyperx_cloud_2_wireless.hpp`):
//!
//! - **Cloud Alpha Wireless** (`03f0:098d`): 31-byte requests `21 BB <cmd>`; `0B` battery
//!   (`[3]` = %), `0C` charging (`[3] == 1`), `03` connection (`[3] == 1` = offline).
//! - **Cloud II Wireless** (`03f0:0696`, `03f0:018b`): 52-byte request `06 FF BB <cmd>`,
//!   20-byte reply echoing the header; `02` battery (`[7]` = %, `[5..=6]` = mV big-endian),
//!   `03` charging (`[4] == 1`).

use std::time::{Duration, SystemTime};

use crate::model::{BatteryCell, BatteryReport, CellRole, ChargingState, PowerState, ReadSource};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::{HidrawDevice, OutputPath};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver, asleep, permission_stub};

/// Kingston / HyperX USB Vendor ID (pre-2021 products).
pub const VENDOR_ID_KINGSTON: u16 = 0x0951;
/// HP (post-acquisition HyperX) USB Vendor ID.
pub const VENDOR_ID_HP: u16 = 0x03F0;

const PID_CLOUD_ALPHA_WIRELESS: u16 = 0x098d;
const PIDS_CLOUD_2_WIRELESS: &[u16] = &[0x0696, 0x018b];
const TIMEOUT: Duration = Duration::from_millis(2000);

/// Builds a Cloud Alpha Wireless request (`21 BB <cmd>`, 31 bytes).
#[must_use]
pub fn build_alpha_query(cmd: u8) -> Vec<u8> {
    let mut pkt = vec![0u8; 31];
    pkt[0] = 0x21;
    pkt[1] = 0xBB;
    pkt[2] = cmd;
    pkt
}

/// Builds a Cloud II Wireless request (`06 FF BB <cmd>`, 52 bytes).
#[must_use]
pub fn build_cloud2_query(cmd: u8) -> Vec<u8> {
    let mut pkt = vec![0u8; 52];
    pkt[0] = 0x06;
    pkt[1] = 0xFF;
    pkt[2] = 0xBB;
    pkt[3] = cmd;
    pkt
}

/// Parses a Cloud II Wireless battery reply (`06 FF BB 02 …`, level at `[7]`).
#[must_use]
pub fn parse_cloud2_response(resp: &[u8], charging: ChargingState) -> Option<PowerState> {
    if resp.len() < 8 || resp[..4] != [0x06, 0xFF, 0xBB, 0x02] {
        return None;
    }
    let pct = resp[7];
    if pct > 100 {
        return None;
    }
    let mv = u16::from_be_bytes([resp[5], resp[6]]);
    Some(PowerState::Available(BatteryReport {
        cells: vec![BatteryCell {
            role: CellRole::Primary,
            percentage: Some(f32::from(pct)),
            coarse: None,
            charging,
            voltage_mv: (2500..=4500).contains(&mv).then_some(u32::from(mv)),
        }],
        source: ReadSource::Vendor("hyperx".into()),
        updated_at: SystemTime::now(),
    }))
}

/// Vendor driver for HyperX wireless headsets.
#[derive(Debug, Default)]
pub struct HyperXDriver;

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HyperXDriver {
    async fn alpha(dev: &HidrawDevice, cmd: u8) -> crate::error::Result<u8> {
        let resp = dev
            .transact(
                build_alpha_query(cmd),
                OutputPath::Interrupt,
                TIMEOUT,
                move |r| r.len() >= 4 && r[0] == 0x21 && r[1] == 0xBB && r[2] == cmd,
            )
            .await?;
        Ok(resp[3])
    }

    async fn cloud2(dev: &HidrawDevice, cmd: u8) -> crate::error::Result<Vec<u8>> {
        dev.transact(
            build_cloud2_query(cmd),
            OutputPath::Interrupt,
            TIMEOUT,
            move |r| r.len() >= 8 && r[..4] == [0x06, 0xFF, 0xBB, cmd],
        )
        .await
    }
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for HyperXDriver {
    fn id(&self) -> &'static str {
        "hyperx"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        info.vendor_id == VENDOR_ID_HP
            && info.has_vendor_collection()
            && (info.product_id == PID_CLOUD_ALPHA_WIRELESS
                || PIDS_CLOUD_2_WIRELESS.contains(&info.product_id))
    }

    fn read_power<'a>(
        &'a self,
        info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            if info.product_id == PID_CLOUD_ALPHA_WIRELESS {
                match Self::alpha(dev, 0x03).await {
                    Ok(0x01) => return Some(asleep()),
                    Ok(_) => {}
                    Err(err) => return permission_stub(&err),
                }
                let charging = match Self::alpha(dev, 0x0C).await {
                    Ok(1) => ChargingState::Charging,
                    Ok(_) => ChargingState::Discharging,
                    Err(_) => ChargingState::Unknown,
                };
                let pct = Self::alpha(dev, 0x0B).await.ok().filter(|p| *p <= 100)?;
                return Some(PowerState::Available(BatteryReport::single(
                    f32::from(pct),
                    charging,
                    ReadSource::Vendor("hyperx".into()),
                )));
            }

            let charging = match Self::cloud2(dev, 0x03).await {
                Ok(r) if r[4] == 1 => ChargingState::Charging,
                Ok(_) => ChargingState::Discharging,
                Err(err) => return permission_stub(&err),
            };
            match Self::cloud2(dev, 0x02).await {
                Ok(resp) => parse_cloud2_response(&resp, charging),
                Err(err) => permission_stub(&err),
            }
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_cloud2_battery() {
        let mut r = [0u8; 20];
        r[..4].copy_from_slice(&[0x06, 0xFF, 0xBB, 0x02]);
        r[5..7].copy_from_slice(&3900u16.to_be_bytes());
        r[7] = 64;
        let p = parse_cloud2_response(&r, ChargingState::Discharging).unwrap();
        let rep = p.report().unwrap();
        assert_eq!(rep.primary_percentage(), Some(64.0));
        assert_eq!(rep.cells[0].voltage_mv, Some(3900));
        assert_eq!(build_alpha_query(0x0B)[..3], [0x21, 0xBB, 0x0B]);
    }
}
