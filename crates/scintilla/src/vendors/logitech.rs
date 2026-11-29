// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Logitech HID++ 2.0 fallback driver (VID `0x046D`).
//!
//! Linux's mainline `hid-logitech-hidpp` driver handles most Unifying/Bolt/Lightspeed devices
//! and registers a `power_supply`; `scintilla` then reads `sysfs` and never probes. This
//! userspace fallback covers devices the kernel does not bind. It only talks to the HID++
//! collection (`0xFF00` usage 1/2, or `0xFF43`), checks every reply's device index, feature
//! index and software ID, and follows the kernel's `hid-logitech-hidpp.c` for the formats:
//!
//! - `0x1004` Unified Battery, function 1: `[4]` %, `[6]` 0 discharging, 1/2 charging, 3 full
//! - `0x1000` Battery Status, function 0: `[4]` %, `[6]` 0 discharging, 1/2/4 charging, 3 full
//! - `0x1001` Battery Voltage, function 0: `[4..=5]` mV BE, `[6]` bit 7 = external power with
//!   `& 0x07`: 0 charging, 1 full, other = not charging

use std::time::{Duration, SystemTime};

use crate::model::{BatteryCell, BatteryReport, CellRole, ChargingState, PowerState, ReadSource};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::{HidrawDevice, OutputPath};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver, permission_stub};

/// Logitech USB Vendor ID.
pub const VENDOR_ID: u16 = 0x046D;

/// HID++ 2.0 Battery Status feature.
pub const FEATURE_BATTERY_STATUS: u16 = 0x1000;
/// HID++ 2.0 Battery Voltage feature (G533/G733/G933/G935/G Pro X headsets, older mice).
pub const FEATURE_BATTERY_VOLTAGE: u16 = 0x1001;
/// HID++ 2.0 Unified Battery feature.
pub const FEATURE_UNIFIED_BATTERY: u16 = 0x1004;

/// Software ID nibble (`0x0A`) embedded in HID++ requests to recognize our replies.
const SW_ID: u8 = 0x0A;
const REPORT_SHORT: u8 = 0x10;
const REPORT_LONG: u8 = 0x11;
const TIMEOUT: Duration = Duration::from_millis(300);

/// Builds a HID++ 2.0 request calling `func` on `feature_index` with `params`.
#[must_use]
pub fn build_request(
    long: bool,
    device_index: u8,
    feature_index: u8,
    func: u8,
    params: &[u8],
) -> Vec<u8> {
    let mut pkt = vec![0u8; if long { 20 } else { 7 }];
    pkt[0] = if long { REPORT_LONG } else { REPORT_SHORT };
    pkt[1] = device_index;
    pkt[2] = feature_index;
    pkt[3] = (func << 4) | SW_ID;
    for (dst, src) in pkt[4..].iter_mut().zip(params) {
        *dst = *src;
    }
    pkt
}

/// Builds a short Root (`0x0000`) GetFeature request resolving `feature_id`.
#[must_use]
pub fn build_feature_lookup(device_index: u8, feature_id: u16) -> Vec<u8> {
    build_request(false, device_index, 0x00, 0, &feature_id.to_be_bytes())
}

/// Builds a short request calling `func` on `feature_index`.
#[must_use]
pub fn build_feature_call(device_index: u8, feature_index: u8, func: u8) -> Vec<u8> {
    build_request(false, device_index, feature_index, func, &[])
}

/// `true` when `resp` answers (or rejects) our request to `feature_index`/`func` on `dev_idx`.
#[must_use]
pub fn is_reply_to(resp: &[u8], dev_idx: u8, feature_index: u8, func: u8) -> bool {
    if resp.len() < 7 || !matches!(resp[0], REPORT_SHORT | REPORT_LONG) || resp[1] != dev_idx {
        return false;
    }
    let ours = (func << 4) | SW_ID;
    (resp[2] == feature_index && resp[3] == ours)
        // HID++ 2.0 error: [id, dev, 0xFF, feature_index, func|sw, error]
        || (resp[2] == 0xFF && resp[3] == feature_index && resp[4] == ours)
        // HID++ 1.0 error (receivers): [0x10, dev, 0x8F, sub_id, address, error]
        || (resp[2] == 0x8F && resp[3] == feature_index)
}

/// Parses a HID++ 2.0 Unified Battery (`0x1004`, func `1`) or Battery Status (`0x1000`, func `0`) reply.
#[must_use]
pub fn parse_battery_reply(resp: &[u8], unified: bool) -> Option<PowerState> {
    if resp.len() < 7
        || !matches!(resp[0], REPORT_SHORT | REPORT_LONG)
        || matches!(resp[2], 0xFF | 0x8F)
    {
        return None;
    }
    let pct = resp[4];
    if pct > 100 {
        return None;
    }
    let charging = match (unified, resp[6]) {
        (_, 0) => ChargingState::Discharging,
        (_, 1 | 2) | (false, 4) => ChargingState::Charging,
        (_, 3) => ChargingState::Full,
        _ => ChargingState::Unknown,
    };
    Some(PowerState::Available(BatteryReport::single(
        f32::from(pct),
        charging,
        ReadSource::Vendor("logitech-hidpp".into()),
    )))
}

/// Approximate single-cell Li-ion state of charge for a voltage in mV (piecewise linear).
#[must_use]
pub fn voltage_to_percent(mv: u16) -> f32 {
    const CURVE: [(f32, f32); 11] = [
        (4186.0, 100.0),
        (4067.0, 90.0),
        (3989.0, 80.0),
        (3922.0, 70.0),
        (3859.0, 60.0),
        (3811.0, 50.0),
        (3778.0, 40.0),
        (3751.0, 30.0),
        (3717.0, 20.0),
        (3653.0, 10.0),
        (3500.0, 0.0),
    ];
    let v = f32::from(mv);
    if v >= CURVE[0].0 {
        return 100.0;
    }
    for pair in CURVE.windows(2) {
        let ((hi_v, hi_p), (lo_v, lo_p)) = (pair[0], pair[1]);
        if v >= lo_v {
            return (lo_p + (v - lo_v) / (hi_v - lo_v) * (hi_p - lo_p)).round();
        }
    }
    0.0
}

/// Parses a HID++ 2.0 Battery Voltage (`0x1001`, func `0`) reply.
#[must_use]
pub fn parse_voltage_reply(resp: &[u8]) -> Option<PowerState> {
    if resp.len() < 7
        || !matches!(resp[0], REPORT_SHORT | REPORT_LONG)
        || matches!(resp[2], 0xFF | 0x8F)
    {
        return None;
    }
    let mv = u16::from_be_bytes([resp[4], resp[5]]);
    if !(3000..=4500).contains(&mv) {
        return None;
    }
    let flags = resp[6];
    let charging = if flags & 0x80 == 0 {
        ChargingState::Discharging
    } else {
        match flags & 0x07 {
            0 => ChargingState::Charging,
            1 => ChargingState::Full,
            _ => ChargingState::NotCharging,
        }
    };
    Some(PowerState::Available(BatteryReport {
        cells: vec![BatteryCell {
            role: CellRole::Primary,
            percentage: Some(voltage_to_percent(mv)),
            coarse: None,
            charging,
            voltage_mv: Some(u32::from(mv)),
        }],
        source: ReadSource::Vendor("logitech-hidpp".into()),
        updated_at: SystemTime::now(),
    }))
}

/// Vendor driver for Logitech HID++ 2.0 devices.
#[derive(Debug, Default)]
pub struct LogitechHidppDriver;

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl LogitechHidppDriver {
    async fn call(
        dev: &HidrawDevice,
        dev_idx: u8,
        feature_index: u8,
        func: u8,
        params: &[u8],
    ) -> crate::error::Result<Vec<u8>> {
        let mut last = Err(crate::error::Error::Timeout(
            dev.path().display().to_string(),
        ));
        // Short reports first; some devices (and all BLE ones) only accept long reports.
        for long in [false, true] {
            last = dev
                .transact(
                    build_request(long, dev_idx, feature_index, func, params),
                    OutputPath::Interrupt,
                    TIMEOUT,
                    move |r| is_reply_to(r, dev_idx, feature_index, func),
                )
                .await;
            if matches!(
                last,
                Ok(_) | Err(crate::error::Error::PermissionDenied { .. })
            ) {
                return last;
            }
        }
        last
    }

    async fn read_index(
        dev: &HidrawDevice,
        dev_idx: u8,
    ) -> Result<Option<PowerState>, crate::error::Error> {
        for (feature_id, func) in [
            (FEATURE_UNIFIED_BATTERY, 1u8),
            (FEATURE_BATTERY_STATUS, 0u8),
            (FEATURE_BATTERY_VOLTAGE, 0u8),
        ] {
            let resp = match Self::call(dev, dev_idx, 0x00, 0, &feature_id.to_be_bytes()).await {
                Ok(r) => r,
                Err(e @ crate::error::Error::PermissionDenied { .. }) => return Err(e),
                // No answer at all: nothing is paired at this index.
                Err(_) => return Ok(None),
            };
            if matches!(resp[2], 0xFF | 0x8F) {
                return Ok(None);
            }
            let feat_idx = resp[4];
            if feat_idx == 0 {
                continue;
            }
            if let Ok(bat) = Self::call(dev, dev_idx, feat_idx, func, &[]).await {
                let parsed = if feature_id == FEATURE_BATTERY_VOLTAGE {
                    parse_voltage_reply(&bat)
                } else {
                    parse_battery_reply(&bat, feature_id == FEATURE_UNIFIED_BATTERY)
                };
                if parsed.is_some() {
                    return Ok(parsed);
                }
            }
        }
        Ok(None)
    }
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for LogitechHidppDriver {
    fn id(&self) -> &'static str {
        "logitech-hidpp"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        info.vendor_id == VENDOR_ID
            && (info.has_collection(0xFF00, 0x01)
                || info.has_collection(0xFF00, 0x02)
                || info.has_usage_page(0xFF43))
    }

    fn read_power<'a>(
        &'a self,
        _info: &'a HidrawDeviceInfo,
        dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            // 0xFF = the device itself (USB/Bluetooth); 1..=6 = receiver slots.
            for dev_idx in [0xFFu8, 1, 2, 3, 4, 5, 6] {
                match Self::read_index(dev, dev_idx).await {
                    Ok(Some(state)) => return Some(state),
                    Ok(None) => {}
                    Err(err) => return permission_stub(&err),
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
    fn parses_unified_battery_reply() {
        let resp = [0x11, 0xFF, 0x07, 0x1A, 73, 0x04, 0x01];
        let state = parse_battery_reply(&resp, true).unwrap();
        let report = state.report().unwrap();
        assert_eq!(report.primary_percentage(), Some(73.0));
        assert_eq!(report.cells[0].charging, ChargingState::Charging);
        assert_eq!(
            parse_battery_reply(&[0x10, 0x01, 0x05, 0x0A, 50, 0, 4], false)
                .unwrap()
                .report()
                .unwrap()
                .cells[0]
                .charging,
            ChargingState::Charging,
            "Battery Status 4 = slow recharge"
        );
    }

    #[test]
    fn parses_voltage_flags_like_the_kernel() {
        let [hi, lo] = 3922u16.to_be_bytes();
        let charging = parse_voltage_reply(&[0x11, 0xFF, 0x08, 0x0A, hi, lo, 0x80]).unwrap();
        let r = charging.report().unwrap();
        assert_eq!(r.primary_percentage(), Some(70.0));
        assert_eq!(r.cells[0].charging, ChargingState::Charging);
        let full = parse_voltage_reply(&[0x11, 0xFF, 0x08, 0x0A, hi, lo, 0x81]).unwrap();
        assert_eq!(
            full.report().unwrap().cells[0].charging,
            ChargingState::Full
        );
        let unplugged = parse_voltage_reply(&[0x11, 0xFF, 0x08, 0x0A, hi, lo, 0x21]).unwrap();
        assert_eq!(
            unplugged.report().unwrap().cells[0].charging,
            ChargingState::Discharging
        );
    }

    #[test]
    fn matches_only_our_replies() {
        assert!(is_reply_to(
            &[0x10, 0x02, 0x00, 0x0A, 0x05, 0, 0],
            0x02,
            0x00,
            0
        ));
        assert!(
            !is_reply_to(&[0x10, 0x02, 0x00, 0x0B, 0x05, 0, 0], 0x02, 0x00, 0),
            "other app's sw id"
        );
        assert!(
            !is_reply_to(&[0x10, 0x03, 0x00, 0x0A, 0x05, 0, 0], 0x02, 0x00, 0),
            "other device"
        );
        assert!(
            is_reply_to(&[0x11, 0x02, 0xFF, 0x00, 0x0A, 0x02, 0], 0x02, 0x00, 0),
            "error frame"
        );
        assert_eq!(
            build_feature_lookup(0xFF, 0x1004),
            vec![0x10, 0xFF, 0x00, 0x0A, 0x10, 0x04, 0x00]
        );
        assert_eq!(build_feature_call(1, 7, 1)[3], 0x1A);
    }
}
