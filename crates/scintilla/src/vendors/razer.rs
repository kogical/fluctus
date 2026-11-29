// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Razer 90-byte USB HID Feature Report battery driver (VID `0x1532`).
//!
//! Razer wireless mice and keyboards require a 90-byte feature report with a
//! transaction ID, command class (`0x07` power), command ID (`0x80` battery level,
//! `0x84` charging status), and an XOR checksum of bytes `2..=87` in byte `88`.
//!
//! Best-effort implementation based on `OpenRazer` protocol documentation.

use std::time::Duration;

use crate::model::{BatteryReport, ChargingState, PowerState, ReadSource};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::HidrawDevice;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver, asleep, permission_stub};

/// Razer USB Vendor ID.
pub const VENDOR_ID: u16 = 0x1532;

const REPORT_LEN: usize = 90;
const STATUS_BUSY: u8 = 0x01;
const STATUS_OK: u8 = 0x02;

/// Vendor driver for Razer wireless peripherals.
#[derive(Debug, Default)]
pub struct RazerDriver;

/// Computes the Razer XOR checksum over bytes `2..=87` of a 90-byte report.
#[must_use]
pub fn compute_crc(report: &[u8]) -> u8 {
    report
        .get(2..88)
        .unwrap_or(&[])
        .iter()
        .fold(0u8, |acc, &b| acc ^ b)
}

/// Builds a 91-byte buffer (leading Report ID `0x00` + 90-byte Razer packet).
#[must_use]
pub fn build_razer_request(transaction_id: u8, command_class: u8, command_id: u8) -> Vec<u8> {
    let mut pkt = [0u8; REPORT_LEN];
    pkt[0] = 0x00; // status: new command
    pkt[1] = transaction_id;
    pkt[5] = 0x02; // data size
    pkt[6] = command_class;
    pkt[7] = command_id;
    pkt[88] = compute_crc(&pkt);

    let mut out = Vec::with_capacity(REPORT_LEN + 1);
    out.push(0x00); // HID Report ID
    out.extend_from_slice(&pkt);
    out
}

/// Parses a Razer battery level response into a percentage (`None` when invalid or asleep).
#[must_use]
pub fn parse_battery_response(raw: &[u8]) -> Option<f32> {
    parse_battery_raw(raw)
        .filter(|&level| level != 0)
        .map(|level| (f32::from(level) * 100.0 / 255.0).round())
}

/// Parses a Razer battery level response into the raw `0..=255` level (accepting either a
/// 90-byte packet or 91 bytes with the Report ID).
#[must_use]
pub fn parse_battery_raw(raw: &[u8]) -> Option<u8> {
    let pkt = if raw.len() == REPORT_LEN + 1 {
        &raw[1..]
    } else if raw.len() >= REPORT_LEN {
        &raw[..REPORT_LEN]
    } else {
        return None;
    };

    // Byte 0: 0x02 = successful response
    if pkt[0] != 0x02 || pkt[88] != compute_crc(pkt) {
        return None;
    }
    // Raw battery level in byte 9 (arguments[1]) is scaled 0..=255.
    Some(pkt[9])
}

/// Parses a Razer charging status response (`command_id = 0x84`).
#[must_use]
pub fn parse_charging_response(raw: &[u8]) -> ChargingState {
    let pkt = if raw.len() == REPORT_LEN + 1 {
        &raw[1..]
    } else if raw.len() >= REPORT_LEN {
        &raw[..REPORT_LEN]
    } else {
        return ChargingState::Unknown;
    };
    if pkt[0] != 0x02 || pkt[88] != compute_crc(pkt) {
        return ChargingState::Unknown;
    }
    match pkt[9] {
        1 => ChargingState::Charging,
        0 => ChargingState::Discharging,
        _ => ChargingState::Unknown,
    }
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl RazerDriver {
    /// Sends one command and reads its reply, retrying while the device reports "busy".
    async fn command(
        dev: &HidrawDevice,
        tx_id: u8,
        class: u8,
        id: u8,
    ) -> crate::error::Result<Option<Vec<u8>>> {
        dev.set_feature_report(build_razer_request(tx_id, class, id))
            .await?;
        for _ in 0..4 {
            tokio::time::sleep(Duration::from_millis(35)).await;
            let resp = dev.get_feature_report(vec![0u8; REPORT_LEN + 1]).await?;
            let pkt = if resp.len() == REPORT_LEN + 1 {
                &resp[1..]
            } else {
                &resp[..]
            };
            match pkt.first() {
                Some(&STATUS_BUSY) => continue,
                Some(&STATUS_OK) if pkt.len() >= REPORT_LEN && pkt[6] == class && pkt[7] == id => {
                    return Ok(Some(resp));
                }
                _ => return Ok(None),
            }
        }
        Ok(None)
    }

    /// OpenRazer's kernel driver exposes `charge_level` (0..=255) and `charge_status` on the HID
    /// device; reading them avoids talking to a device the kernel already owns.
    async fn openrazer_sysfs(info: &HidrawDeviceInfo) -> Option<PowerState> {
        let dir = info.hid_device_path.as_ref()?;
        let level = tokio::fs::read_to_string(dir.join("charge_level"))
            .await
            .ok()?;
        let level: u16 = level.trim().parse().ok()?;
        let charging = match tokio::fs::read_to_string(dir.join("charge_status"))
            .await
            .ok()?
            .trim()
        {
            "1" => ChargingState::Charging,
            "0" => ChargingState::Discharging,
            _ => ChargingState::Unknown,
        };
        if level == 0 {
            return Some(asleep());
        }
        Some(PowerState::Available(BatteryReport::single(
            (f32::from(level.min(255)) * 100.0 / 255.0).round(),
            charging,
            ReadSource::Vendor("razer".into()),
        )))
    }
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for RazerDriver {
    fn id(&self) -> &'static str {
        "razer"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        // OpenRazer sends control reports to the device's first interface (a mouse interface
        // for mice and receivers). Feature reports are never sent to anything else.
        info.vendor_id == VENDOR_ID && matches!(info.interface_number, Some(0) | None)
    }

    fn read_power<'a>(
        &'a self,
        info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            if let Some(state) = Self::openrazer_sysfs(info).await {
                return Some(state);
            }
            // Transaction IDs differ per generation: 0xFF (older), 0x3F, 0x1F (HyperSpeed).
            for tx_id in [0x1Fu8, 0x3F, 0xFF] {
                let resp = match Self::command(dev, tx_id, 0x07, 0x80).await {
                    Ok(Some(r)) => r,
                    Ok(None) => continue,
                    Err(err) => return permission_stub(&err),
                };
                let Some(raw) = parse_battery_raw(&resp) else {
                    continue;
                };
                if raw == 0 {
                    // HyperSpeed dongles report a sleeping peripheral as 0.
                    return Some(asleep());
                }
                let charging = match Self::command(dev, tx_id, 0x07, 0x84).await {
                    Ok(Some(r)) => parse_charging_response(&r),
                    _ => ChargingState::Unknown,
                };
                return Some(PowerState::Available(BatteryReport::single(
                    (f32::from(raw) * 100.0 / 255.0).round(),
                    charging,
                    ReadSource::Vendor("razer".into()),
                )));
            }
            None
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn validates_checksum_and_scales_battery() {
        let mut pkt = [0u8; REPORT_LEN];
        pkt[0] = 0x02;
        pkt[6] = 0x07;
        pkt[7] = 0x80;
        pkt[9] = 128; // ~50%
        pkt[88] = compute_crc(&pkt);
        assert_eq!(parse_battery_response(&pkt), Some(50.0));

        // Corrupt checksum must fail
        pkt[88] ^= 0xFF;
        assert_eq!(parse_battery_response(&pkt), None);
    }
}
