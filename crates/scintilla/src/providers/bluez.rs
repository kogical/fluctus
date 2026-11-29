// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Async BlueZ D-Bus provider (`org.bluez.Device1`, `org.bluez.Battery1`,
//! direct BLE GATT Battery Service `0x180F`/`0x2A19`, and passive `ManufacturerData`).

use std::collections::HashMap;
use std::time::{Duration, SystemTime};

use zbus::zvariant::{OwnedObjectPath, OwnedValue, Value};
use zbus::{Connection, proxy};

use crate::model::{
    BatteryCell, BatteryReport, CellRole, ChargingState, DeviceAddress, DeviceCategory, PowerState,
    RawObservation, ReadSource, Transport, UnavailableReason,
};

/// Standard Bluetooth SIG Battery Level characteristic UUID (`0x2A19`).
const GATT_BATTERY_LEVEL_UUID: &str = "00002a19-0000-1000-8000-00805f9b34fb";
/// Characteristic User Description descriptor (`0x2901`).
const GATT_USER_DESCRIPTION_UUID: &str = "00002901-0000-1000-8000-00805f9b34fb";
/// Upper bound for an active GATT read; BlueZ's own D-Bus timeout is 25 s.
const GATT_READ_TIMEOUT: Duration = Duration::from_secs(2);

type ManagedObjects = HashMap<OwnedObjectPath, HashMap<String, HashMap<String, OwnedValue>>>;

#[proxy(
    interface = "org.freedesktop.DBus.ObjectManager",
    default_service = "org.bluez",
    default_path = "/"
)]
trait BluezObjectManager {
    fn get_managed_objects(&self) -> zbus::Result<ManagedObjects>;
}

#[proxy(
    interface = "org.bluez.GattCharacteristic1",
    default_service = "org.bluez"
)]
trait GattCharacteristic {
    fn read_value(&self, options: HashMap<&str, Value<'_>>) -> zbus::Result<Vec<u8>>;
}

#[proxy(interface = "org.bluez.GattDescriptor1", default_service = "org.bluez")]
trait GattDescriptor {
    fn read_value(&self, options: HashMap<&str, Value<'_>>) -> zbus::Result<Vec<u8>>;
}

/// Snapshot of a connected BlueZ device, including optional manufacturer BLE data
/// so vendor modules (e.g. Apple AirPods) can inspect it without a second D-Bus round-trip.
#[derive(Debug, Clone)]
pub struct BluezDeviceSnapshot {
    /// BlueZ object path, e.g. `/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF`.
    pub path: String,
    pub mac: [u8; 6],
    /// `Modalias` (`bluetooth:v004Cp200Ed0100`), when the device reported one.
    pub modalias: Option<String>,
    pub name: String,
    pub uuids: Vec<String>,
    pub manufacturer_data: HashMap<u16, Vec<u8>>,
    pub(crate) observation: RawObservation,
}

/// Discovers all connected BlueZ devices (stubs + `Battery1` + direct multi-cell GATT BAS).
pub(crate) async fn discover(conn: &Connection) -> Vec<BluezDeviceSnapshot> {
    let Ok(om) = BluezObjectManagerProxy::new(conn).await else {
        return Vec::new();
    };
    let Ok(objects) = om.get_managed_objects().await else {
        return Vec::new();
    };

    // Index GATT 0x2A19 characteristics by parent device object path prefix. BlueZ hides
    // them while its battery plugin claims the service (the default); then `Battery1` below
    // is all there is.
    let mut gatt_battery_chars: HashMap<String, Vec<GattBatteryChar>> = HashMap::new();
    for (path, ifaces) in &objects {
        if let Some(ch) = ifaces.get("org.bluez.GattCharacteristic1")
            && let Some(uuid) = get_string(ch, "UUID")
            && uuid.eq_ignore_ascii_case(GATT_BATTERY_LEVEL_UUID)
        {
            let p = path.as_str();
            if let Some(dev_prefix) = extract_device_prefix(p) {
                let description = objects.iter().find_map(|(dpath, difaces)| {
                    let desc = difaces.get("org.bluez.GattDescriptor1")?;
                    let parent = dpath.as_str().rsplit_once('/')?.0;
                    (parent == p
                        && get_string(desc, "UUID")?
                            .eq_ignore_ascii_case(GATT_USER_DESCRIPTION_UUID))
                    .then(|| (dpath.as_str().to_string(), get_bytes(desc, "Value")))
                });
                gatt_battery_chars
                    .entry(dev_prefix)
                    .or_default()
                    .push(GattBatteryChar {
                        path: p.to_string(),
                        cached: get_bytes(ch, "Value").and_then(|v| v.first().copied()),
                        description,
                    });
            }
        }
    }

    let mut snapshots = Vec::new();
    for (path, ifaces) in &objects {
        let Some(dev) = ifaces.get("org.bluez.Device1") else {
            continue;
        };
        if !get_bool(dev, "Connected").unwrap_or(false) {
            continue;
        }
        let Some(addr_str) = get_string(dev, "Address") else {
            continue;
        };
        let Some(mac) = DeviceAddress::parse_mac(&addr_str) else {
            continue;
        };

        let name = get_string(dev, "Alias")
            .or_else(|| get_string(dev, "Name"))
            .unwrap_or_else(|| addr_str.clone());
        let icon = get_string(dev, "Icon").unwrap_or_default();
        let addr_type = get_string(dev, "AddressType").unwrap_or_default();
        let uuids = get_string_vec(dev, "UUIDs");
        let manufacturer_data = get_manufacturer_data(dev);
        let modalias = get_string(dev, "Modalias");

        let transport = if addr_type.eq_ignore_ascii_case("random")
            || gatt_battery_chars.contains_key(path.as_str())
        {
            Transport::Ble
        } else {
            Transport::BluetoothClassic
        };

        let category = map_bluez_icon(&icon, &name);

        // 1. Try direct BLE GATT BAS (supports multi-cell devices like ZMK split keyboards).
        let mut power = PowerState::Unavailable {
            reason: UnavailableReason::UnsupportedProtocol,
        };
        if let Some(chars) = gatt_battery_chars.get(path.as_str()) {
            let mut sorted = chars.clone();
            sorted.sort_by(|a, b| a.path.cmp(&b.path));
            let mut cells = Vec::new();
            for (idx, ch) in sorted.iter().enumerate() {
                // Prefer the value BlueZ already cached (from notifications or an earlier read)
                // so discovery does not wake the peripheral's radio every time.
                let level = match ch.cached {
                    Some(v) => Some(v),
                    None => read_gatt_battery_level(conn, &ch.path).await,
                };
                if let Some(pct) = level {
                    let description = match &ch.description {
                        Some((_, Some(bytes))) => Some(String::from_utf8_lossy(bytes).into_owned()),
                        Some((dpath, None)) => read_gatt_descriptor(conn, dpath)
                            .await
                            .map(|b| String::from_utf8_lossy(&b).into_owned()),
                        None => None,
                    };
                    let role = description
                        .as_deref()
                        .and_then(role_from_description)
                        .unwrap_or_else(|| role_by_position(sorted.len(), idx));
                    cells.push(BatteryCell {
                        role,
                        percentage: Some(f32::from(pct.min(100))),
                        coarse: None,
                        charging: ChargingState::Unknown,
                        voltage_mv: None,
                    });
                }
            }
            if !cells.is_empty() {
                power = PowerState::Available(BatteryReport {
                    cells,
                    source: ReadSource::BleGattBas,
                    updated_at: SystemTime::now(),
                });
            }
        }

        // 2. Fall back to BlueZ `org.bluez.Battery1` (covers single-cell GATT + PipeWire HFP).
        if power.is_stub()
            && let Some(bat) = ifaces.get("org.bluez.Battery1")
            && let Some(pct) = get_u8(bat, "Percentage")
        {
            power = PowerState::Available(BatteryReport::single(
                f32::from(pct.min(100)),
                ChargingState::Unknown,
                ReadSource::BluezBattery1,
            ));
        }

        let observation = RawObservation {
            addresses: vec![DeviceAddress::BluetoothMac(mac)],
            name: Some(name.clone()),
            vendor: None,
            model: None,
            vendor_id: None,
            product_id: None,
            category,
            transport,
            power,
        };

        snapshots.push(BluezDeviceSnapshot {
            path: path.as_str().to_string(),
            mac,
            modalias,
            name,
            uuids,
            manufacturer_data,
            observation,
        });
    }

    snapshots
}

#[derive(Debug, Clone)]
struct GattBatteryChar {
    path: String,
    cached: Option<u8>,
    /// `(descriptor path, cached value)` of the characteristic's User Description.
    description: Option<(String, Option<Vec<u8>>)>,
}

async fn read_gatt_battery_level(conn: &Connection, char_path: &str) -> Option<u8> {
    let proxy = GattCharacteristicProxy::builder(conn)
        .path(char_path)
        .ok()?
        .build()
        .await
        .ok()?;
    let bytes = tokio::time::timeout(GATT_READ_TIMEOUT, proxy.read_value(HashMap::new()))
        .await
        .ok()?
        .ok()?;
    bytes.first().copied()
}

async fn read_gatt_descriptor(conn: &Connection, desc_path: &str) -> Option<Vec<u8>> {
    let proxy = GattDescriptorProxy::builder(conn)
        .path(desc_path)
        .ok()?
        .build()
        .await
        .ok()?;
    tokio::time::timeout(GATT_READ_TIMEOUT, proxy.read_value(HashMap::new()))
        .await
        .ok()?
        .ok()
}

/// Maps a Battery Level User Description (ZMK: "Central", "Peripheral 0", …) to a cell role.
fn role_from_description(desc: &str) -> Option<CellRole> {
    let lower = desc.to_ascii_lowercase();
    if lower.contains("left") {
        Some(CellRole::Left)
    } else if lower.contains("right") {
        Some(CellRole::Right)
    } else if lower.contains("case") {
        Some(CellRole::Case)
    } else if lower.contains("dongle") || lower.contains("dock") {
        Some(CellRole::Dock)
    } else if lower.contains("central") || lower.contains("main") {
        Some(CellRole::Primary)
    } else if lower.contains("peripheral") {
        Some(CellRole::Spare)
    } else {
        None
    }
}

/// Fallback roles when characteristics carry no description: one cell is the device, two are a
/// split pair (ZMK puts the central, usually the left half, first), more are central + parts.
fn role_by_position(count: usize, idx: usize) -> CellRole {
    match (count, idx) {
        (1, _) => CellRole::Primary,
        (2, 0) => CellRole::Left,
        (2, _) => CellRole::Right,
        (_, 0) => CellRole::Primary,
        _ => CellRole::Spare,
    }
}

fn extract_device_prefix(gatt_path: &str) -> Option<String> {
    // e.g. `/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF/service0010/char0011`
    let idx = gatt_path.find("/service")?;
    Some(gatt_path[..idx].to_string())
}

fn map_bluez_icon(icon: &str, name: &str) -> DeviceCategory {
    match icon {
        "input-mouse" => DeviceCategory::Mouse,
        "input-keyboard" => DeviceCategory::Keyboard,
        "input-gaming" => DeviceCategory::Controller,
        "input-tablet" => DeviceCategory::Tablet,
        "audio-headset" => DeviceCategory::Headset,
        "audio-headphones" => DeviceCategory::Headphones,
        "audio-card" => DeviceCategory::Speaker,
        "phone" => DeviceCategory::Phone,
        _ => {
            #[cfg(feature = "sysfs")]
            {
                crate::providers::sysfs::infer_category_from_name(name)
            }
            #[cfg(not(feature = "sysfs"))]
            {
                let _ = name;
                DeviceCategory::Unknown
            }
        }
    }
}

fn get_string(map: &HashMap<String, OwnedValue>, key: &str) -> Option<String> {
    map.get(key).and_then(|v| String::try_from(v.clone()).ok())
}

fn get_bool(map: &HashMap<String, OwnedValue>, key: &str) -> Option<bool> {
    map.get(key).and_then(|v| bool::try_from(v.clone()).ok())
}

fn get_bytes(map: &HashMap<String, OwnedValue>, key: &str) -> Option<Vec<u8>> {
    map.get(key)
        .and_then(|v| Vec::<u8>::try_from(v.clone()).ok())
        .filter(|v| !v.is_empty())
}

fn get_u8(map: &HashMap<String, OwnedValue>, key: &str) -> Option<u8> {
    map.get(key).and_then(|v| u8::try_from(v.clone()).ok())
}

fn get_string_vec(map: &HashMap<String, OwnedValue>, key: &str) -> Vec<String> {
    map.get(key)
        .and_then(|v| Vec::<String>::try_from(v.clone()).ok())
        .unwrap_or_default()
}

fn get_manufacturer_data(map: &HashMap<String, OwnedValue>) -> HashMap<u16, Vec<u8>> {
    let Some(raw) = map.get("ManufacturerData") else {
        return HashMap::new();
    };
    let Ok(dict) = HashMap::<u16, OwnedValue>::try_from(raw.clone()) else {
        return HashMap::new();
    };
    let mut out = HashMap::new();
    for (company_id, val) in dict {
        if let Ok(bytes) = Vec::<u8>::try_from(val) {
            out.insert(company_id, bytes);
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn assigns_gatt_cell_roles() {
        assert_eq!(role_from_description("Peripheral 0"), Some(CellRole::Spare));
        assert_eq!(role_from_description("Left half"), Some(CellRole::Left));
        assert_eq!(role_from_description("Central"), Some(CellRole::Primary));
        assert_eq!(role_by_position(1, 0), CellRole::Primary);
        assert_eq!(role_by_position(2, 1), CellRole::Right);
        assert_eq!(
            role_by_position(3, 2),
            CellRole::Spare,
            "a third ZMK part is not a case"
        );
    }
}
