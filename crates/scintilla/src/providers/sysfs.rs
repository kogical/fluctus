// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Async Linux `sysfs` provider for `/sys/class/power_supply/*` and USB/HID stub discovery.

use std::path::{Path, PathBuf};

use tokio::fs;

use crate::model::{
    BatteryCell, BatteryReport, CellRole, ChargingState, CoarseLevel, DeviceAddress,
    DeviceCategory, PowerState, RawObservation, ReadSource, Transport, UnavailableReason,
};

/// Metadata discovered for a `/dev/hidraw*` node from `sysfs`.
#[derive(Debug, Clone)]
pub struct HidrawDeviceInfo {
    pub dev_path: PathBuf,
    pub sysfs_path: PathBuf,
    pub name: String,
    pub vendor_id: u16,
    pub product_id: u16,
    pub bus_type: u16,
    pub uniq: Option<String>,
    pub phys: Option<String>,
    pub interface_number: Option<u8>,
    /// `bInterfaceProtocol` of the USB interface (`1` boot keyboard, `2` boot mouse, `0` other).
    pub interface_protocol: Option<u8>,
    /// Canonical `/sys/devices/...` path of the parent HID device (shared with any kernel
    /// `power_supply` the device's driver registers).
    pub hid_device_path: Option<PathBuf>,
    /// `true` when a kernel driver already registered a `power_supply` for this HID device
    /// (`hid-logitech-hidpp`, `hid-corsair-void`, `hid-steelseries`, …); vendor probing is then
    /// pointless and is skipped.
    pub has_kernel_battery: bool,
    /// Top-level application collections as `(usage_page, usage)`, read from the
    /// world-readable `sysfs` report descriptor (no hidraw permission needed).
    pub collections: Vec<(u16, u16)>,
}

impl HidrawDeviceInfo {
    /// Returns `true` when the node exposes a top-level collection on `usage_page`.
    #[must_use]
    pub fn has_usage_page(&self, usage_page: u16) -> bool {
        self.collections.iter().any(|&(page, _)| page == usage_page)
    }

    /// Returns `true` when the node exposes a vendor-defined (`0xFF00..=0xFFFF`) collection.
    /// Drivers that send output reports must only talk to such nodes: writing a vendor
    /// packet to a keyboard interface can land on its LED output report.
    #[must_use]
    pub fn has_vendor_collection(&self) -> bool {
        self.collections.iter().any(|&(page, _)| page >= 0xFF00)
    }

    /// Returns `true` when the node exposes collection `(usage_page, usage)`.
    #[must_use]
    pub fn has_collection(&self, usage_page: u16, usage: u16) -> bool {
        self.collections.contains(&(usage_page, usage))
    }

    /// Stable key for the physical device behind this node (all interfaces share it), used to
    /// probe each device once.
    #[must_use]
    pub fn physical_key(&self) -> String {
        let phys = self
            .phys
            .as_deref()
            .map_or("", |p| p.split('/').next().unwrap_or(p));
        format!(
            "{:04x}:{:04x}:{:04x}:{}:{}",
            self.bus_type,
            self.vendor_id,
            self.product_id,
            self.uniq.as_deref().unwrap_or(""),
            phys
        )
    }
}

/// Discovers power supplies from `/sys/class/power_supply/*`.
pub(crate) async fn discover_power_supplies() -> Vec<RawObservation> {
    let root = Path::new("/sys/class/power_supply");
    let mut entries = match fs::read_dir(root).await {
        Ok(rd) => rd,
        Err(_) => return Vec::new(),
    };

    let mut observations = Vec::new();
    while let Ok(Some(entry)) = entries.next_entry().await {
        let path = entry.path();
        if let Some(obs) = read_power_supply(&path).await {
            observations.push(obs);
        }
    }
    observations
}

/// Reads a single `/sys/class/power_supply/<name>` entry.
pub(crate) async fn read_power_supply(path: &Path) -> Option<RawObservation> {
    let dir_name = path.file_name()?.to_string_lossy().to_string();
    let supply_type = read_trimmed(path.join("type")).await.unwrap_or_default();

    // Skip mains/AC adapters unless we want them; focus on batteries & UPSes.
    if supply_type.eq_ignore_ascii_case("Mains") {
        return None;
    }

    let capacity_file = path.join("capacity");
    let level_file = path.join("capacity_level");
    let is_battery =
        supply_type.eq_ignore_ascii_case("Battery") || supply_type.eq_ignore_ascii_case("UPS");
    // USB / USB-C (UCSI) / wireless-charger supplies are power sources, not batteries.
    if !is_battery
        && !fs::try_exists(&capacity_file).await.unwrap_or(false)
        && !fs::try_exists(&level_file).await.unwrap_or(false)
    {
        return None;
    }

    let present = read_trimmed(path.join("present"))
        .await
        .map(|v| v != "0")
        .unwrap_or(true);
    if !present {
        return None;
    }

    let capacity = read_trimmed(path.join("capacity"))
        .await
        .and_then(|s| s.parse::<f32>().ok());
    let coarse = read_trimmed(path.join("capacity_level"))
        .await
        .as_deref()
        .and_then(parse_capacity_level);
    let status = read_trimmed(path.join("status"))
        .await
        .as_deref()
        .map(parse_charging_status)
        .unwrap_or(ChargingState::Unknown);
    let voltage_mv = read_trimmed(path.join("voltage_now"))
        .await
        .and_then(|s| s.parse::<u64>().ok())
        .map(|uv| (uv / 1000) as u32);

    let model = read_trimmed(path.join("model_name")).await;
    let vendor = read_trimmed(path.join("manufacturer")).await;
    let scope = read_trimmed(path.join("scope")).await.unwrap_or_default();

    let mut addresses = vec![DeviceAddress::SysfsPath(path.to_path_buf())];

    // A battery registered by a HID driver sits under its HID device; the same directory is the
    // parent of that device's hidraw node, which links the two (e.g. `hidpp_battery_0`).
    let parent = fs::canonicalize(path.join("device")).await.ok();
    let hid_bus = parent.as_deref().and_then(hid_bus_of);
    if let Some(dir) = parent.clone().filter(|_| hid_bus.is_some()) {
        addresses.push(DeviceAddress::SysfsPath(dir));
    }

    // Kernel HID power supplies often encode the Bluetooth MAC in the directory name
    // (`hid-aa:bb:cc:dd:ee:ff-battery`, `sony_controller_battery_aa:bb:…`) or in `serial_number`.
    if let Some(mac) = extract_mac_from_str(&dir_name) {
        addresses.push(DeviceAddress::BluetoothMac(mac));
    } else if let Some(serial) = read_trimmed(path.join("serial_number")).await
        && let Some(mac) = DeviceAddress::parse_mac(&serial)
    {
        addresses.push(DeviceAddress::BluetoothMac(mac));
    }

    let transport = match hid_bus {
        Some(BUS_BLUETOOTH) => Transport::BluetoothClassic,
        Some(BUS_USB) if scope.eq_ignore_ascii_case("Device") && dir_name.starts_with("hidpp") => {
            Transport::WirelessDongle
        }
        Some(BUS_USB) => Transport::Usb,
        Some(_) => Transport::Unknown,
        None if scope.eq_ignore_ascii_case("Device") => Transport::Unknown,
        None => Transport::Internal,
    };

    let category = if supply_type.eq_ignore_ascii_case("UPS") {
        DeviceCategory::Ups
    } else if scope.eq_ignore_ascii_case("System") || dir_name.starts_with("BAT") {
        DeviceCategory::Laptop
    } else {
        infer_category_from_name(model.as_deref().unwrap_or(&dir_name))
    };

    let power = if capacity.is_some() || coarse.is_some() {
        PowerState::Available(BatteryReport {
            cells: vec![BatteryCell {
                role: CellRole::Primary,
                percentage: capacity.map(|c| c.clamp(0.0, 100.0)),
                coarse,
                charging: status,
                voltage_mv,
            }],
            source: ReadSource::Sysfs,
            updated_at: std::time::SystemTime::now(),
        })
    } else {
        PowerState::Unavailable {
            reason: UnavailableReason::ReadError("power_supply has no capacity attribute".into()),
        }
    };

    Some(RawObservation {
        addresses,
        name: model.clone().or(Some(dir_name)),
        vendor,
        model,
        vendor_id: None,
        product_id: None,
        category,
        transport,
        power,
    })
}

/// Enumerates all `/sys/class/hidraw/hidraw*` nodes asynchronously.
pub(crate) async fn enumerate_hidraw_devices() -> Vec<HidrawDeviceInfo> {
    let root = Path::new("/sys/class/hidraw");
    let mut entries = match fs::read_dir(root).await {
        Ok(rd) => rd,
        Err(_) => return Vec::new(),
    };

    let mut devices = Vec::new();
    while let Ok(Some(entry)) = entries.next_entry().await {
        let node_name = entry.file_name().to_string_lossy().to_string();
        if !node_name.starts_with("hidraw") {
            continue;
        }
        let sysfs_path = entry.path();
        let uevent_path = sysfs_path.join("device/uevent");
        let Ok(uevent) = fs::read_to_string(&uevent_path).await else {
            continue;
        };

        let mut name = String::new();
        let mut bus_type = 0u16;
        let mut vendor_id = 0u16;
        let mut product_id = 0u16;
        let mut uniq = None;
        let mut phys = None;

        for line in uevent.lines() {
            if let Some(val) = line.strip_prefix("HID_NAME=") {
                name = val.trim().to_string();
            } else if let Some(val) = line.strip_prefix("HID_ID=") {
                let parts: Vec<&str> = val.trim().split(':').collect();
                if parts.len() == 3 {
                    bus_type = u16::from_str_radix(parts[0], 16).unwrap_or(0);
                    vendor_id = u16::from_str_radix(parts[1], 16).unwrap_or(0);
                    product_id = u16::from_str_radix(parts[2], 16).unwrap_or(0);
                }
            } else if let Some(val) = line.strip_prefix("HID_UNIQ=") {
                let v = val.trim();
                if !v.is_empty() {
                    uniq = Some(v.to_string());
                }
            } else if let Some(val) = line.strip_prefix("HID_PHYS=") {
                let v = val.trim();
                if !v.is_empty() {
                    phys = Some(v.to_string());
                }
            }
        }

        // USB interface number / protocol from the parent USB interface.
        let interface_number = read_trimmed(sysfs_path.join("device/../bInterfaceNumber"))
            .await
            .and_then(|s| u8::from_str_radix(s.trim(), 16).ok());
        let interface_protocol = read_trimmed(sysfs_path.join("device/../bInterfaceProtocol"))
            .await
            .and_then(|s| u8::from_str_radix(s.trim(), 16).ok());
        let hid_device_path = fs::canonicalize(sysfs_path.join("device")).await.ok();
        let has_kernel_battery = match fs::read_dir(sysfs_path.join("device/power_supply")).await {
            Ok(mut rd) => rd.next_entry().await.ok().flatten().is_some(),
            Err(_) => false,
        };

        let collections = fs::read(sysfs_path.join("device/report_descriptor"))
            .await
            .map(|desc| parse_top_level_collections(&desc))
            .unwrap_or_default();

        devices.push(HidrawDeviceInfo {
            dev_path: PathBuf::from(format!("/dev/{node_name}")),
            sysfs_path,
            name,
            vendor_id,
            product_id,
            bus_type,
            uniq,
            phys,
            interface_number,
            interface_protocol,
            hid_device_path,
            has_kernel_battery,
            collections,
        });
    }
    devices
}

/// Discovers connected HID devices as baseline stubs so devices without readable
/// batteries are still surfaced to consumers.
pub(crate) async fn discover_hid_stubs(hidraw_devices: &[HidrawDeviceInfo]) -> Vec<RawObservation> {
    let mut observations = Vec::new();
    for info in hidraw_devices {
        if info.vendor_id == 0 && info.product_id == 0 {
            continue;
        }

        let mut addresses = hid_addresses(info);

        // Bus 0x0005 is BUS_BLUETOOTH in Linux <linux/input.h>.
        let transport = if info.bus_type == 0x0005 {
            if let Some(ref uniq) = info.uniq
                && let Some(mac) = DeviceAddress::parse_mac(uniq)
            {
                addresses.push(DeviceAddress::BluetoothMac(mac));
            }
            Transport::BluetoothClassic
        } else {
            Transport::Usb
        };

        let category = infer_category_from_name(&info.name);
        observations.push(RawObservation {
            addresses,
            name: (!info.name.is_empty()).then(|| info.name.clone()),
            vendor: None,
            model: None,
            vendor_id: Some(info.vendor_id),
            product_id: Some(info.product_id),
            category,
            transport,
            power: PowerState::Unavailable {
                reason: UnavailableReason::UnsupportedProtocol,
            },
        });
    }
    observations
}

/// Lists the top-level application collections of a HID report descriptor as
/// `(usage_page, usage)` pairs, in descriptor order.
#[must_use]
pub fn parse_top_level_collections(desc: &[u8]) -> Vec<(u16, u16)> {
    let mut out = Vec::new();
    let mut usage_page: u16 = 0;
    let mut usage: Option<u32> = None;
    let mut depth: u32 = 0;
    let mut i = 0;

    while i < desc.len() {
        let prefix = desc[i];
        if prefix == 0xFE {
            // Long item: [0xFE, data_size, long_item_tag, data...]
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

        match ((prefix >> 2) & 0x03, (prefix >> 4) & 0x0F) {
            // Global: Usage Page
            (1, 0x00) => usage_page = val as u16,
            // Local: Usage (a 4-byte usage carries its own page in the high half)
            (2, 0x00) => usage = Some(val),
            // Main: Collection
            (0, 0x0A) => {
                if depth == 0 && val == 0x01 {
                    let (page, id) = match usage {
                        Some(u) if data_len == 4 && u > 0xFFFF => ((u >> 16) as u16, u as u16),
                        Some(u) => (usage_page, u as u16),
                        None => (usage_page, 0),
                    };
                    out.push((page, id));
                }
                depth += 1;
                usage = None;
            }
            // Main: End Collection
            (0, 0x0C) => depth = depth.saturating_sub(1),
            // Other main items clear local state.
            (0, _) => usage = None,
            _ => {}
        }
        i += 1 + data_len;
    }
    out
}

async fn read_trimmed(path: PathBuf) -> Option<String> {
    fs::read_to_string(path)
        .await
        .ok()
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty())
}

fn parse_charging_status(s: &str) -> ChargingState {
    match s.trim().to_ascii_lowercase().as_str() {
        "charging" => ChargingState::Charging,
        "discharging" => ChargingState::Discharging,
        "full" => ChargingState::Full,
        "not charging" => ChargingState::NotCharging,
        _ => ChargingState::Unknown,
    }
}

fn parse_capacity_level(s: &str) -> Option<CoarseLevel> {
    match s.trim().to_ascii_lowercase().as_str() {
        "critical" => Some(CoarseLevel::Critical),
        "low" => Some(CoarseLevel::Low),
        "normal" => Some(CoarseLevel::Normal),
        "high" => Some(CoarseLevel::High),
        "full" => Some(CoarseLevel::Full),
        _ => None,
    }
}

const BUS_USB: u16 = 0x0003;
const BUS_BLUETOOTH: u16 = 0x0005;

/// Bus type of a HID device directory named `BBBB:VVVV:PPPP.NNNN`.
fn hid_bus_of(dir: &Path) -> Option<u16> {
    let name = dir.file_name()?.to_str()?;
    let (bus, rest) = name.split_once(':')?;
    rest.contains('.').then_some(())?;
    u16::from_str_radix(bus, 16).ok()
}

/// Addresses every observation of a hidraw node carries, so the vendor probe, the HID stub and
/// any kernel `power_supply` of the same device merge.
pub(crate) fn hid_addresses(info: &HidrawDeviceInfo) -> Vec<DeviceAddress> {
    let mut addresses = vec![
        DeviceAddress::HidrawPath(info.dev_path.clone()),
        DeviceAddress::Usb {
            vendor_id: info.vendor_id,
            product_id: info.product_id,
            serial: info.uniq.clone(),
            bus_addr: None,
        },
    ];
    if let Some(dir) = &info.hid_device_path {
        addresses.push(DeviceAddress::SysfsPath(dir.clone()));
    }
    addresses
}

fn extract_mac_from_str(s: &str) -> Option<[u8; 6]> {
    // Finds `aa:bb:cc:dd:ee:ff` anywhere: `hid-<mac>-battery`, `ps-controller-battery-<mac>`,
    // `sony_controller_battery_<mac>`, `nintendo_switch_controller_battery_<mac>`.
    let bytes = s.as_bytes();
    (0..bytes.len().saturating_sub(16)).find_map(|i| {
        let window = s.get(i..i + 17)?;
        let boundary_ok = |j: Option<&u8>| j.is_none_or(|c| !c.is_ascii_hexdigit() && *c != b':');
        (boundary_ok(i.checked_sub(1).and_then(|j| bytes.get(j))) && boundary_ok(bytes.get(i + 17)))
            .then(|| DeviceAddress::parse_mac(window))
            .flatten()
    })
}

/// Best-effort category heuristic from a device's product string.
#[must_use]
pub(crate) fn infer_category_from_name(name: &str) -> DeviceCategory {
    let lower = name.to_ascii_lowercase();
    // RGB/LED controllers and similar accessories are not game controllers.
    if lower.contains("led controller")
        || lower.contains("aura")
        || lower.contains("rgb controller")
    {
        return DeviceCategory::Unknown;
    }
    if lower.contains("mouse")
        || lower.contains("viper")
        || lower.contains("deathadder")
        || lower.contains("basilisk")
        || lower.contains("aerox")
        || lower.contains("mx master")
        || lower.contains("keychron m")
    {
        DeviceCategory::Mouse
    } else if lower.contains("keyboard") || lower.contains("keychron k") || lower.contains("corne")
    {
        DeviceCategory::Keyboard
    } else if lower.contains("airpods") || lower.contains("buds") || lower.contains("wf-1000") {
        DeviceCategory::Earbuds
    } else if lower.contains("headset")
        || lower.contains("arctis")
        || lower.contains("virtuoso")
        || lower.contains("corsair void")
        || lower.contains("cloud ")
    {
        DeviceCategory::Headset
    } else if lower.contains("wh-1000")
        || lower.contains("quietcomfort")
        || lower.contains("headphone")
    {
        DeviceCategory::Headphones
    } else if lower.contains("dualsense")
        || lower.contains("dualshock")
        || lower.contains("xbox")
        || lower.contains("controller")
        || lower.contains("gamepad")
    {
        DeviceCategory::Controller
    } else if lower.contains("wacom") || lower.contains("tablet") {
        DeviceCategory::Tablet
    } else if lower
        .split(|c: char| !c.is_ascii_alphanumeric())
        .any(|w| w == "ups")
    {
        DeviceCategory::Ups
    } else {
        DeviceCategory::Unknown
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn extracts_mac_from_sysfs_hid_name() {
        assert_eq!(
            extract_mac_from_str("hid-aa:bb:cc:dd:ee:ff-battery"),
            Some([0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF])
        );
        assert_eq!(
            extract_mac_from_str("ps-controller-battery-11:22:33:44:55:66"),
            Some([0x11, 0x22, 0x33, 0x44, 0x55, 0x66])
        );
        assert_eq!(
            extract_mac_from_str("sony_controller_battery_11:22:33:44:55:66"),
            Some([0x11, 0x22, 0x33, 0x44, 0x55, 0x66])
        );
        assert_eq!(extract_mac_from_str("hidpp_battery_0"), None);
        assert_eq!(
            hid_bus_of(Path::new("/sys/devices/x/0005:046D:B023.0001")),
            Some(BUS_BLUETOOTH)
        );
    }

    #[test]
    fn infers_categories() {
        assert_eq!(
            infer_category_from_name("Keychron M6"),
            DeviceCategory::Mouse
        );
        assert_eq!(
            infer_category_from_name("AirPods Pro"),
            DeviceCategory::Earbuds
        );
        assert_eq!(
            infer_category_from_name("SteelSeries Arctis Nova 7"),
            DeviceCategory::Headset
        );
        assert_eq!(
            infer_category_from_name("Sony WH-1000XM5"),
            DeviceCategory::Headphones
        );
        assert_eq!(
            infer_category_from_name("AsusTek Computer Inc. AURA LED Controller"),
            DeviceCategory::Unknown
        );
    }

    #[test]
    fn lists_top_level_collections() {
        // Captured from a Keychron Link-KM receiver (3434:d029), interface 1: a bridge
        // collection on page 0x8C followed by the vendor mouse collection on 0xFFC1, then a
        // nested-collection consumer page.
        let desc: &[u8] = &[
            0x05, 0x8c, 0x09, 0x01, 0xa1, 0x01, 0x85, 0xb1, 0x09, 0x02, 0x81, 0x02, 0xc0, //
            0x06, 0xc1, 0xff, 0x09, 0x01, 0xa1, 0x01, 0x85, 0xb4, 0x09, 0x02, 0x81, 0x02, 0xc0,
            0x05, 0x01, 0x09, 0x04, 0xa1, 0x01, 0xa1, 0x02, 0x09, 0x30, 0x81, 0x02, 0xc0, 0xc0,
        ];
        assert_eq!(
            parse_top_level_collections(desc),
            vec![(0x008C, 0x01), (0xFFC1, 0x01), (0x0001, 0x04)]
        );
        // VIA raw HID (QMK/ZMK) collection used by Keychron keyboards and receivers.
        let via = [0x06, 0x60, 0xff, 0x09, 0x61, 0xa1, 0x01, 0xc0];
        assert_eq!(parse_top_level_collections(&via), vec![(0xFF60, 0x61)]);
    }
}
