// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! EPOS / Sennheiser GSP 370 (`1395:009a`).
//!
//! From HeadsetControl (`lib/devices/sennheiser_gsp370.hpp`): the dongle does not report its
//! battery over HID at all. It exposes a CDC-ACM serial port next to its HID interface and
//! answers HCI-style vendor commands at 921600 baud: `01 9C FC 00` reads the battery, the
//! reply is `04 0E <len> 01 9C FC <status> <level>` (status `0x0C` = headset off). The
//! driver matches the HID node (so the device is found), then talks to the sibling
//! `/dev/ttyACM*` of the same USB device. Linux only.

use std::time::Duration;

use crate::model::{BatteryReport, ChargingState, PowerState, ReadSource};
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::hidraw::HidrawDevice;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::providers::sysfs::HidrawDeviceInfo;
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
use crate::vendors::{BoxFuture, HidVendorDriver, asleep};

/// Sennheiser / EPOS USB Vendor ID.
pub const VENDOR_ID: u16 = 0x1395;
/// GSP 370 dongle PID.
pub const PID_GSP_370: u16 = 0x009A;

const REQUEST: [u8; 4] = [0x01, 0x9C, 0xFC, 0x00];
#[cfg_attr(not(target_os = "linux"), allow(dead_code))]
const TIMEOUT: Duration = Duration::from_millis(800);

/// Battery read request bytes.
#[must_use]
pub fn build_battery_query() -> Vec<u8> {
    REQUEST.to_vec()
}

/// Parses a `04 0E <len> 01 9C FC <status> <level>` reply anywhere in `buf`.
#[must_use]
pub fn parse_battery_response(buf: &[u8]) -> Option<PowerState> {
    let pos = buf.windows(2).position(|w| w == [0x04, 0x0E])?;
    let frame = &buf[pos..];
    if frame.len() < 8 || frame[3..6] != [0x01, 0x9C, 0xFC] {
        return None;
    }
    match frame[6] {
        0x00 if frame[7] <= 100 => Some(PowerState::Available(BatteryReport::single(
            f32::from(frame[7]),
            ChargingState::Unknown,
            ReadSource::Vendor("epos".into()),
        ))),
        0x0C => Some(asleep()),
        _ => None,
    }
}

/// Vendor driver for the EPOS / Sennheiser GSP 370.
#[derive(Debug, Default)]
pub struct EposDriver;

#[cfg(all(feature = "hidraw", feature = "sysfs", target_os = "linux"))]
mod serial {
    use std::io::{Read, Write};
    use std::os::fd::AsRawFd;
    use std::path::{Path, PathBuf};
    use std::time::Instant;

    use super::{REQUEST, TIMEOUT};

    /// Finds `/dev/ttyACM*` belonging to the same USB device as the hidraw node.
    pub(super) fn find_tty(hid_device: &Path) -> Option<PathBuf> {
        // hid device: …/<usb-dev>/<usb-dev>:1.N/0003:1395:009A.XXXX
        let usb_dev = hid_device.parent()?.parent()?;
        for iface in std::fs::read_dir(usb_dev).ok()?.flatten() {
            let tty_dir = iface.path().join("tty");
            if let Ok(mut entries) = std::fs::read_dir(&tty_dir)
                && let Some(Ok(tty)) = entries.next()
            {
                return Some(PathBuf::from("/dev").join(tty.file_name()));
            }
        }
        None
    }

    pub(super) fn query(tty: &Path) -> std::io::Result<Vec<u8>> {
        let mut file = std::fs::OpenOptions::new()
            .read(true)
            .write(true)
            .custom_flags_noctty()
            .open(tty)?;
        let fd = file.as_raw_fd();
        // SAFETY: `fd` is an open tty; `tio` is fully initialized by `tcgetattr` before use.
        unsafe {
            let mut tio: libc::termios = std::mem::zeroed();
            if libc::tcgetattr(fd, &mut tio) != 0 {
                return Err(std::io::Error::last_os_error());
            }
            libc::cfmakeraw(&mut tio);
            libc::cfsetspeed(&mut tio, libc::B921600);
            tio.c_cc[libc::VMIN] = 0;
            tio.c_cc[libc::VTIME] = 1; // reads return after 100 ms of silence
            if libc::tcsetattr(fd, libc::TCSANOW, &tio) != 0 {
                return Err(std::io::Error::last_os_error());
            }
            libc::tcflush(fd, libc::TCIOFLUSH);
        }
        file.write_all(&REQUEST)?;
        let deadline = Instant::now() + TIMEOUT;
        let mut out = Vec::new();
        let mut chunk = [0u8; 64];
        while Instant::now() < deadline {
            let n = file.read(&mut chunk)?;
            out.extend_from_slice(&chunk[..n]);
            if super::parse_battery_response(&out).is_some() {
                break;
            }
        }
        Ok(out)
    }

    trait NoCtty {
        fn custom_flags_noctty(&mut self) -> &mut Self;
    }
    impl NoCtty for std::fs::OpenOptions {
        fn custom_flags_noctty(&mut self) -> &mut Self {
            use std::os::unix::fs::OpenOptionsExt;
            self.custom_flags(libc::O_NOCTTY)
        }
    }
}

#[cfg(all(feature = "hidraw", feature = "sysfs"))]
impl HidVendorDriver for EposDriver {
    fn id(&self) -> &'static str {
        "epos"
    }

    fn matches(&self, info: &HidrawDeviceInfo) -> bool {
        info.vendor_id == VENDOR_ID && info.product_id == PID_GSP_370
    }

    fn read_power<'a>(
        &'a self,
        info: &'a HidrawDeviceInfo,
        _dev: &'a HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>> {
        Box::pin(async move {
            #[cfg(target_os = "linux")]
            {
                let hid = info.hid_device_path.clone()?;
                let reply = tokio::task::spawn_blocking(move || {
                    let tty = serial::find_tty(&hid)?;
                    match serial::query(&tty) {
                        Ok(buf) => Some(Ok(buf)),
                        Err(e) if e.kind() == std::io::ErrorKind::PermissionDenied => {
                            Some(Err(tty))
                        }
                        Err(_) => None,
                    }
                })
                .await
                .ok()??;
                match reply {
                    Ok(buf) => parse_battery_response(&buf),
                    // ttyACM nodes belong to the `uucp`/`dialout` group, not to udev's uaccess.
                    Err(path) => Some(PowerState::Unavailable {
                        reason: crate::model::UnavailableReason::PermissionDenied { path },
                    }),
                }
            }
            #[cfg(not(target_os = "linux"))]
            {
                let _ = info;
                None
            }
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_gsp370_battery() {
        let ok = [0x04, 0x0E, 0x06, 0x01, 0x9C, 0xFC, 0x00, 80];
        assert_eq!(
            parse_battery_response(&ok)
                .unwrap()
                .report()
                .unwrap()
                .primary_percentage(),
            Some(80.0)
        );
        let off = [0xAA, 0x04, 0x0E, 0x06, 0x01, 0x9C, 0xFC, 0x0C, 0x00];
        assert!(parse_battery_response(&off).unwrap().is_stub());
        assert_eq!(build_battery_query(), vec![0x01, 0x9C, 0xFC, 0x00]);
    }
}
