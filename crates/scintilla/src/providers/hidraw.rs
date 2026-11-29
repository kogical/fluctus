// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Pure-Rust async Linux `/dev/hidraw*` transport and standard USB HID Power
//! Device / Battery System (`Usage Page 0x84` / `0x85`) reader.
//!
//! Every call opens the node, does its work on Tokio's blocking pool and closes it again. On
//! other operating systems every call returns [`Error::Unsupported`].

use std::path::{Path, PathBuf};
use std::time::Duration;

use crate::error::{Error, Result};
use crate::model::{BatteryReport, ChargingState, ReadSource};

/// Standard USB HID Power Device Usage Page (`0x84`).
pub const HID_USAGE_PAGE_POWER_DEVICE: u16 = 0x0084;
/// Standard USB HID Battery System Usage Page (`0x85`).
pub const HID_USAGE_PAGE_BATTERY_SYSTEM: u16 = 0x0085;
/// Usage `0x66` on Battery System Page: `RemainingCapacity`.
const USAGE_REMAINING_CAPACITY: u16 = 0x0066;

/// How a request leaves the host in [`HidrawDevice::transact`].
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum OutputPath {
    /// `write(2)` on the hidraw node: the interrupt OUT endpoint when the interface has one
    /// (the kernel falls back to `SET_REPORT(Output)` when it has none).
    Interrupt,
    /// `HIDIOCSOUTPUT`: a `SET_REPORT(Output)` control transfer. Some receivers (Keychron Link)
    /// ignore their interrupt OUT endpoint and only answer requests sent this way.
    SetReport,
}

/// Async handle to a Linux `/dev/hidraw*` device.
#[derive(Debug, Clone)]
pub struct HidrawDevice {
    path: PathBuf,
}

impl HidrawDevice {
    /// Creates a handle targeting `path` (e.g. `/dev/hidraw3`).
    #[must_use]
    pub fn new(path: impl Into<PathBuf>) -> Self {
        Self { path: path.into() }
    }

    /// Returns the `/dev/hidraw*` path.
    #[must_use]
    pub fn path(&self) -> &Path {
        &self.path
    }

    /// Reads the raw HID report descriptor via `HIDIOCGRDESC`.
    pub async fn report_descriptor(&self) -> Result<Vec<u8>> {
        let path = self.path.clone();
        blocking(move || sys::read_report_descriptor(&path)).await
    }

    /// Issues a `HIDIOCGFEATURE` ioctl (`GET_REPORT(Feature)`). `buf[0]` must contain the
    /// Report ID; the reply keeps it in `buf[0]`.
    pub async fn get_feature_report(&self, buf: Vec<u8>) -> Result<Vec<u8>> {
        let path = self.path.clone();
        blocking(move || sys::get_report(&path, sys::ReportKind::Feature, buf)).await
    }

    /// Issues a `HIDIOCGINPUT` ioctl (`GET_REPORT(Input)`, Linux 5.11+). `buf[0]` must contain
    /// the Report ID.
    pub async fn get_input_report(&self, buf: Vec<u8>) -> Result<Vec<u8>> {
        let path = self.path.clone();
        blocking(move || sys::get_report(&path, sys::ReportKind::Input, buf)).await
    }

    /// Issues a `HIDIOCSFEATURE` ioctl (`SET_REPORT(Feature)`). `buf[0]` must contain the
    /// Report ID.
    pub async fn set_feature_report(&self, buf: Vec<u8>) -> Result<usize> {
        let path = self.path.clone();
        blocking(move || sys::set_feature(&path, &buf)).await
    }

    /// Writes an output report with `write(2)` (interrupt OUT, or `SET_REPORT(Output)` when the
    /// interface has no OUT endpoint). `buf[0]` must contain the Report ID.
    pub async fn write_report(&self, buf: Vec<u8>) -> Result<()> {
        let path = self.path.clone();
        blocking(move || sys::write(&path, &buf)).await
    }

    /// Sends `request` over `path`, then returns the first input report accepted by `accept`
    /// within `timeout`. Reports already queued before the request are discarded, and
    /// unrelated reports (asynchronous notifications) are skipped.
    pub async fn transact<F>(
        &self,
        request: Vec<u8>,
        path: OutputPath,
        timeout: Duration,
        accept: F,
    ) -> Result<Vec<u8>>
    where
        F: Fn(&[u8]) -> bool + Send + 'static,
    {
        let dev_path = self.path.clone();
        blocking(move || sys::transact(&dev_path, &request, path, timeout, &accept)).await
    }

    /// Waits up to `timeout` for an input report accepted by `accept` without sending anything
    /// (for devices that only report on change, such as the PULSE 3D dongle).
    pub async fn listen<F>(&self, timeout: Duration, accept: F) -> Result<Vec<u8>>
    where
        F: Fn(&[u8]) -> bool + Send + 'static,
    {
        let dev_path = self.path.clone();
        blocking(move || sys::listen(&dev_path, timeout, &accept)).await
    }

    /// Attempts to read a standard USB HID Battery System (`Usage Page 0x85`)
    /// `RemainingCapacity` (`0x66`) feature report from this device.
    pub async fn read_standard_hid_battery(&self) -> Result<Option<BatteryReport>> {
        let desc = self.report_descriptor().await?;
        let Some(field) = find_remaining_capacity(&desc) else {
            return Ok(None);
        };
        let mut req = vec![0u8; 1 + field.report_bytes.max(1)];
        req[0] = field.report_id;
        let resp = self.get_feature_report(req).await?;
        let Some(raw) = field.extract(&resp) else {
            return Err(Error::Protocol {
                source_name: "hid-power-page",
                detail: "feature report shorter than its descriptor".into(),
            });
        };
        let Some(pct) = field.percentage(raw) else {
            return Ok(None);
        };
        Ok(Some(BatteryReport::single(
            pct,
            ChargingState::Unknown,
            ReadSource::HidPowerPage,
        )))
    }
}

async fn blocking<T, F>(f: F) -> Result<T>
where
    F: FnOnce() -> Result<T> + Send + 'static,
    T: Send + 'static,
{
    tokio::task::spawn_blocking(f)
        .await
        .map_err(|e| Error::Io(std::io::Error::other(e)))?
}

#[cfg_attr(not(target_os = "linux"), allow(dead_code))]
fn map_io_err(path: &Path, err: std::io::Error) -> Error {
    if err.kind() == std::io::ErrorKind::PermissionDenied {
        Error::PermissionDenied {
            path: path.to_path_buf(),
        }
    } else {
        Error::Io(err)
    }
}

#[cfg(target_os = "linux")]
mod sys {
    use std::fs::OpenOptions;
    use std::io::{Read, Write};
    use std::os::fd::AsRawFd;
    use std::path::Path;
    use std::time::{Duration, Instant};

    use super::{OutputPath, map_io_err};
    use crate::error::{Error, Result};

    #[derive(Clone, Copy)]
    pub(super) enum ReportKind {
        Feature,
        Input,
    }

    const fn ioc(dir: u32, ty: u32, nr: u32, size: usize) -> libc::Ioctl {
        ((dir << 30) | (ty << 8) | nr | ((size as u32) << 16)) as libc::Ioctl
    }
    const READ_WRITE: u32 = 3;
    const READ: u32 = 2;
    const H: u32 = b'H' as u32;

    #[repr(C)]
    struct HidrawReportDescriptor {
        size: u32,
        value: [u8; 4096],
    }

    fn open(path: &Path, write: bool) -> Result<std::fs::File> {
        OpenOptions::new()
            .read(true)
            .write(write)
            .open(path)
            .map_err(|e| map_io_err(path, e))
    }

    fn last_err(path: &Path) -> Error {
        map_io_err(path, std::io::Error::last_os_error())
    }

    pub(super) fn read_report_descriptor(path: &Path) -> Result<Vec<u8>> {
        let file = open(path, false)?;
        let mut size: libc::c_int = 0;
        let req_size = ioc(READ, H, 0x01, std::mem::size_of::<libc::c_int>());
        // SAFETY: `file` is a valid hidraw fd and `size` is a valid `c_int`.
        if unsafe { libc::ioctl(file.as_raw_fd(), req_size, &mut size) } < 0 {
            return Err(last_err(path));
        }
        let clamped = usize::try_from(size).unwrap_or(0).min(4096);
        let mut desc = HidrawReportDescriptor {
            size: clamped as u32,
            value: [0u8; 4096],
        };
        let req_desc = ioc(READ, H, 0x02, std::mem::size_of::<HidrawReportDescriptor>());
        // SAFETY: `desc` matches `struct hidraw_report_descriptor` in `<linux/hidraw.h>`.
        if unsafe { libc::ioctl(file.as_raw_fd(), req_desc, &mut desc) } < 0 {
            return Err(last_err(path));
        }
        Ok(desc.value[..clamped].to_vec())
    }

    pub(super) fn get_report(path: &Path, kind: ReportKind, mut buf: Vec<u8>) -> Result<Vec<u8>> {
        let file = open(path, true)?;
        let nr = match kind {
            ReportKind::Feature => 0x07,
            ReportKind::Input => 0x0A,
        };
        // SAFETY: `file` is a valid hidraw fd and `buf` is a valid mutable byte buffer
        // whose length matches the ioctl size encoding.
        let rc = unsafe {
            libc::ioctl(
                file.as_raw_fd(),
                ioc(READ_WRITE, H, nr, buf.len()),
                buf.as_mut_ptr(),
            )
        };
        if rc < 0 {
            return Err(last_err(path));
        }
        buf.truncate(usize::try_from(rc).unwrap_or(0));
        Ok(buf)
    }

    pub(super) fn set_feature(path: &Path, buf: &[u8]) -> Result<usize> {
        let file = open(path, true)?;
        // SAFETY: `file` is a valid hidraw fd and `buf` is valid for `buf.len()` bytes.
        let rc = unsafe {
            libc::ioctl(
                file.as_raw_fd(),
                ioc(READ_WRITE, H, 0x06, buf.len()),
                buf.as_ptr(),
            )
        };
        if rc < 0 {
            return Err(last_err(path));
        }
        Ok(usize::try_from(rc).unwrap_or(0))
    }

    fn poll_readable(file: &std::fs::File, timeout: Duration) -> std::io::Result<bool> {
        let mut pfd = libc::pollfd {
            fd: file.as_raw_fd(),
            events: libc::POLLIN,
            revents: 0,
        };
        let timeout_ms = timeout.as_millis().min(i32::MAX as u128) as libc::c_int;
        // SAFETY: `pfd` points to a valid stack `pollfd`.
        let ready = unsafe { libc::poll(&mut pfd, 1, timeout_ms) };
        if ready < 0 {
            return Err(std::io::Error::last_os_error());
        }
        Ok(ready > 0)
    }

    fn wait_for(
        file: &mut std::fs::File,
        path: &Path,
        timeout: Duration,
        accept: &dyn Fn(&[u8]) -> bool,
    ) -> Result<Vec<u8>> {
        let mut buf = [0u8; 256];
        let deadline = Instant::now() + timeout;
        loop {
            let remaining = deadline.saturating_duration_since(Instant::now());
            if remaining.is_zero()
                || !poll_readable(file, remaining).map_err(|e| map_io_err(path, e))?
            {
                return Err(Error::Timeout(path.display().to_string()));
            }
            let n = file.read(&mut buf).map_err(|e| map_io_err(path, e))?;
            if accept(&buf[..n]) {
                return Ok(buf[..n].to_vec());
            }
        }
    }

    pub(super) fn transact(
        path: &Path,
        request: &[u8],
        output: OutputPath,
        timeout: Duration,
        accept: &dyn Fn(&[u8]) -> bool,
    ) -> Result<Vec<u8>> {
        let mut file = open(path, true)?;
        let mut buf = [0u8; 256];

        // Drop reports that were queued before our request.
        while poll_readable(&file, Duration::ZERO).map_err(|e| map_io_err(path, e))? {
            if file.read(&mut buf).map_err(|e| map_io_err(path, e))? == 0 {
                break;
            }
        }

        match output {
            OutputPath::Interrupt => {
                file.write_all(request).map_err(|e| map_io_err(path, e))?;
            }
            OutputPath::SetReport => {
                let mut req = request.to_vec();
                // SAFETY: `file` is a valid hidraw fd and `req` is a valid buffer whose length
                // matches the ioctl size encoding (HIDIOCSOUTPUT, Linux >= 5.11).
                let rc = unsafe {
                    libc::ioctl(
                        file.as_raw_fd(),
                        ioc(READ_WRITE, H, 0x0B, req.len()),
                        req.as_mut_ptr(),
                    )
                };
                if rc < 0 {
                    return Err(last_err(path));
                }
            }
        }
        wait_for(&mut file, path, timeout, accept)
    }

    pub(super) fn listen(
        path: &Path,
        timeout: Duration,
        accept: &dyn Fn(&[u8]) -> bool,
    ) -> Result<Vec<u8>> {
        let mut file = open(path, false)?;
        wait_for(&mut file, path, timeout, accept)
    }

    pub(super) fn write(path: &Path, buf: &[u8]) -> Result<()> {
        open(path, true)?
            .write_all(buf)
            .map_err(|e| map_io_err(path, e))
    }
}

#[cfg(not(target_os = "linux"))]
mod sys {
    use std::path::Path;
    use std::time::Duration;

    use super::OutputPath;
    use crate::error::{Error, Result};

    const UNSUPPORTED: Error = Error::Unsupported("hidraw is Linux-only");

    #[derive(Clone, Copy)]
    pub(super) enum ReportKind {
        Feature,
        Input,
    }

    pub(super) fn read_report_descriptor(_: &Path) -> Result<Vec<u8>> {
        Err(UNSUPPORTED)
    }
    pub(super) fn get_report(_: &Path, _: ReportKind, _: Vec<u8>) -> Result<Vec<u8>> {
        Err(UNSUPPORTED)
    }
    pub(super) fn set_feature(_: &Path, _: &[u8]) -> Result<usize> {
        Err(UNSUPPORTED)
    }
    pub(super) fn transact(
        _: &Path,
        _: &[u8],
        _: OutputPath,
        _: Duration,
        _: &dyn Fn(&[u8]) -> bool,
    ) -> Result<Vec<u8>> {
        Err(UNSUPPORTED)
    }
    pub(super) fn listen(_: &Path, _: Duration, _: &dyn Fn(&[u8]) -> bool) -> Result<Vec<u8>> {
        Err(UNSUPPORTED)
    }
    pub(super) fn write(_: &Path, _: &[u8]) -> Result<()> {
        Err(UNSUPPORTED)
    }
}

/// Location and scale of a `RemainingCapacity` field inside a Feature report.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct CapacityField {
    /// Report ID (`0` when the descriptor declares none).
    pub report_id: u8,
    /// Bit offset of the field inside the report payload (after the Report ID byte).
    pub bit_offset: u32,
    /// Field size in bits.
    pub bit_size: u32,
    /// Logical maximum (the value that means "full").
    pub logical_max: i64,
    /// Total payload bytes of this Feature report.
    pub report_bytes: usize,
}

impl CapacityField {
    /// Extracts the raw value from a `GET_REPORT(Feature)` reply that starts with the Report ID.
    #[must_use]
    pub fn extract(&self, resp: &[u8]) -> Option<u32> {
        let payload = resp.get(1..)?;
        let mut value = 0u32;
        for bit in 0..self.bit_size.min(32) {
            let pos = self.bit_offset + bit;
            let byte = *payload.get(usize::try_from(pos / 8).ok()?)?;
            if byte >> (pos % 8) & 1 == 1 {
                value |= 1 << bit;
            }
        }
        Some(value)
    }

    /// Converts a raw value into a percentage, honoring a logical maximum other than 100.
    #[must_use]
    pub fn percentage(&self, raw: u32) -> Option<f32> {
        let max = if self.logical_max > 0 {
            self.logical_max as f32
        } else {
            100.0
        };
        let raw = raw as f32;
        (raw <= max).then(|| (raw * 100.0 / max).clamp(0.0, 100.0))
    }
}

/// Scans a USB HID report descriptor for a Feature report exposing
/// `Usage Page (Battery System 0x85)` + `Usage (RemainingCapacity 0x66)` and returns where
/// the field sits.
#[must_use]
pub fn find_remaining_capacity(desc: &[u8]) -> Option<CapacityField> {
    use std::collections::HashMap;

    let mut i = 0;
    let mut usage_page: u16 = 0;
    let mut report_id: u8 = 0;
    let mut report_size: u32 = 0;
    let mut report_count: u32 = 0;
    let mut logical_max: i64 = 0;
    let mut usages: Vec<u32> = Vec::new();
    // Bits used so far per Feature report ID.
    let mut feature_bits: HashMap<u8, u32> = HashMap::new();
    let mut found: Option<CapacityField> = None;

    while i < desc.len() {
        let prefix = desc[i];
        if prefix == 0xFE {
            let len = desc.get(i + 1).copied().unwrap_or(0) as usize;
            i = i.saturating_add(3 + len);
            continue;
        }
        let data_len = match prefix & 0x03 {
            3 => 4,
            n => n as usize,
        };
        if i + 1 + data_len > desc.len() {
            break;
        }
        let data = &desc[i + 1..i + 1 + data_len];
        let val = data
            .iter()
            .rev()
            .fold(0u32, |acc, &b| (acc << 8) | u32::from(b));
        let signed = match data_len {
            1 => i64::from(data[0] as i8),
            2 => i64::from(i16::from_le_bytes([data[0], data[1]])),
            4 => i64::from(val as i32),
            _ => 0,
        };

        match ((prefix >> 2) & 0x03, (prefix >> 4) & 0x0F) {
            (1, 0x00) => usage_page = val as u16,
            (1, 0x02) => logical_max = signed,
            (1, 0x07) => report_size = val,
            (1, 0x08) => report_id = val as u8,
            (1, 0x09) => report_count = val,
            (2, 0x00) => {
                let full = if data_len == 4 {
                    val
                } else {
                    (u32::from(usage_page) << 16) | val
                };
                usages.push(full);
            }
            // Main: Feature
            (0, 0x0B) => {
                let start = *feature_bits.get(&report_id).unwrap_or(&0);
                let wanted = (u32::from(HID_USAGE_PAGE_BATTERY_SYSTEM) << 16)
                    | u32::from(USAGE_REMAINING_CAPACITY);
                if found.is_none()
                    && let Some(idx) = usages.iter().position(|&u| u == wanted)
                {
                    // Usages map onto fields in order; the last usage repeats for extra fields.
                    let idx = u32::try_from(idx)
                        .unwrap_or(0)
                        .min(report_count.saturating_sub(1));
                    found = Some(CapacityField {
                        report_id,
                        bit_offset: start + idx * report_size,
                        bit_size: report_size,
                        logical_max: if logical_max <= 0 && report_size > 0 && report_size < 32 {
                            (1i64 << report_size) - 1
                        } else {
                            logical_max
                        },
                        report_bytes: 0,
                    });
                }
                feature_bits.insert(report_id, start + report_size * report_count);
                usages.clear();
            }
            // Other main items (Input, Output, Collection, End Collection) clear local usages.
            (0, _) => usages.clear(),
            _ => {}
        }
        i += 1 + data_len;
    }

    found.map(|mut f| {
        let bits = feature_bits.get(&f.report_id).copied().unwrap_or(0);
        f.report_bytes = usize::try_from(bits.div_ceil(8)).unwrap_or(0);
        f
    })
}

/// Report ID of the first `RemainingCapacity` Feature report, if any.
#[must_use]
pub fn find_remaining_capacity_report_id(desc: &[u8]) -> Option<u8> {
    find_remaining_capacity(desc).map(|f| f.report_id)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn finds_battery_system_remaining_capacity_report_id() {
        // Usage Page (Battery System), Report ID (0x0C), Usage (RemainingCapacity),
        // Report Size 8, Report Count 1, Logical Max 100, Feature (Data,Var,Abs)
        let desc = [
            0x05, 0x85, 0x85, 0x0C, 0x09, 0x66, 0x75, 0x08, 0x95, 0x01, 0x25, 0x64, 0xB1, 0x02,
        ];
        let field = find_remaining_capacity(&desc).unwrap();
        assert_eq!(field.report_id, 0x0C);
        assert_eq!(field.bit_offset, 0);
        assert_eq!(field.report_bytes, 1);
        assert_eq!(
            field.percentage(field.extract(&[0x0C, 87]).unwrap()),
            Some(87.0)
        );
    }

    #[test]
    fn locates_capacity_after_other_fields_and_scales_logical_max() {
        // Report 0x0C: RunTimeToEmpty (16 bit) first, then RemainingCapacity (8 bit, max 255).
        let desc = [
            0x05, 0x85, 0x85, 0x0C, //
            0x09, 0x68, 0x75, 0x10, 0x95, 0x01, 0x27, 0xFF, 0xFF, 0x00, 0x00, 0xB1, 0x02, //
            0x09, 0x66, 0x75, 0x08, 0x95, 0x01, 0x26, 0xFF, 0x00, 0xB1, 0x02,
        ];
        let field = find_remaining_capacity(&desc).unwrap();
        assert_eq!(field.bit_offset, 16);
        assert_eq!(field.report_bytes, 3);
        let raw = field.extract(&[0x0C, 0x10, 0x0E, 0xFF]).unwrap();
        assert_eq!(field.percentage(raw), Some(100.0));
    }

    #[test]
    fn ignores_non_battery_descriptors() {
        let desc = [0x05, 0x01, 0x09, 0x02, 0x81, 0x02];
        assert_eq!(find_remaining_capacity_report_id(&desc), None);
    }
}
