// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Async GSConnect D-Bus provider (`org.gnome.Shell.Extensions.GSConnect`) via `zbus`.
//!
//! GNOME's implementation of the KDE Connect protocol exposes paired devices via
//! `org.freedesktop.DBus.ObjectManager` at `/org/gnome/Shell/Extensions/GSConnect`
//! and battery state on `org.gnome.Shell.Extensions.GSConnect.Plugin.Battery`.

use std::collections::HashMap;

use zbus::zvariant::{OwnedObjectPath, OwnedValue};
use zbus::{Connection, proxy};

use crate::model::{
    BatteryReport, ChargingState, DeviceAddress, DeviceCategory, PowerState, RawObservation,
    ReadSource, Transport, UnavailableReason,
};

const GSCONNECT_SERVICE: &str = "org.gnome.Shell.Extensions.GSConnect";
const GSCONNECT_ROOT: &str = "/org/gnome/Shell/Extensions/GSConnect";
const IFACE_DEVICE: &str = "org.gnome.Shell.Extensions.GSConnect.Device";
const IFACE_BATTERY: &str = "org.gnome.Shell.Extensions.GSConnect.Plugin.Battery";

type ManagedObjects = HashMap<OwnedObjectPath, HashMap<String, HashMap<String, OwnedValue>>>;

#[proxy(
    interface = "org.freedesktop.DBus.ObjectManager",
    default_service = "org.gnome.Shell.Extensions.GSConnect",
    default_path = "/org/gnome/Shell/Extensions/GSConnect"
)]
trait GsConnectObjectManager {
    fn get_managed_objects(&self) -> zbus::Result<ManagedObjects>;
}

/// Discovers connected GSConnect devices on the session D-Bus.
pub(crate) async fn discover(conn: &Connection) -> Vec<RawObservation> {
    let Ok(proxy) = GsConnectObjectManagerProxy::builder(conn)
        .destination(GSCONNECT_SERVICE)
        .and_then(|b| b.path(GSCONNECT_ROOT))
    else {
        return Vec::new();
    };
    let Ok(om) = proxy.build().await else {
        return Vec::new();
    };
    let Ok(objects) = om.get_managed_objects().await else {
        return Vec::new();
    };

    let mut observations = Vec::new();
    for (path, ifaces) in objects {
        let Some(dev_props) = ifaces.get(IFACE_DEVICE) else {
            continue;
        };
        let connected = prop_bool(dev_props, "Connected").unwrap_or(false);
        let paired = prop_bool(dev_props, "Paired").unwrap_or(false);
        if !connected || !paired {
            continue;
        }

        let id = path
            .as_str()
            .rsplit('/')
            .next()
            .unwrap_or(path.as_str())
            .to_string();
        let name = prop_str(dev_props, "Name").filter(|s| !s.trim().is_empty());
        let dev_type = prop_str(dev_props, "Type").unwrap_or_default();

        let power = if let Some(bat_props) = ifaces.get(IFACE_BATTERY) {
            let level = prop_i32(bat_props, "Level").unwrap_or(-1);
            let charging = prop_bool(bat_props, "Charging").unwrap_or(false);
            parse_battery_reading(level, charging)
        } else {
            PowerState::Unavailable {
                reason: UnavailableReason::UnsupportedProtocol,
            }
        };

        observations.push(RawObservation {
            addresses: vec![DeviceAddress::GsConnectId(id)],
            name,
            vendor: None,
            model: None,
            vendor_id: None,
            product_id: None,
            category: map_device_type(&dev_type),
            transport: Transport::Network,
            power,
        });
    }
    observations
}

fn prop_str(props: &HashMap<String, OwnedValue>, key: &str) -> Option<String> {
    props.get(key).and_then(|v| String::try_from(v.clone()).ok())
}

fn prop_bool(props: &HashMap<String, OwnedValue>, key: &str) -> Option<bool> {
    props.get(key).and_then(|v| bool::try_from(v.clone()).ok())
}

fn prop_i32(props: &HashMap<String, OwnedValue>, key: &str) -> Option<i32> {
    props.get(key).and_then(|v| {
        i32::try_from(v.clone())
            .ok()
            .or_else(|| u32::try_from(v.clone()).ok().map(|n| n as i32))
            .or_else(|| i64::try_from(v.clone()).ok().map(|n| n as i32))
    })
}

/// Converts raw GSConnect `(level, charging)` values into a [`PowerState`].
#[must_use]
pub fn parse_battery_reading(level: i32, is_charging: bool) -> PowerState {
    if !(0..=100).contains(&level) {
        return PowerState::Unavailable {
            reason: UnavailableReason::UnsupportedProtocol,
        };
    }
    let charging = if is_charging {
        if level == 100 {
            ChargingState::Full
        } else {
            ChargingState::Charging
        }
    } else {
        ChargingState::Discharging
    };
    PowerState::Available(BatteryReport::single(
        level as f32,
        charging,
        ReadSource::GsConnect,
    ))
}

/// Maps GSConnect's `Type` property string to [`DeviceCategory`].
#[must_use]
pub fn map_device_type(dev_type: &str) -> DeviceCategory {
    match dev_type.to_ascii_lowercase().as_str() {
        "phone" | "smartphone" => DeviceCategory::Phone,
        "tablet" => DeviceCategory::Tablet,
        "laptop" => DeviceCategory::Laptop,
        _ => DeviceCategory::Unknown,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_gsconnect_battery_and_type() {
        assert_eq!(map_device_type("phone"), DeviceCategory::Phone);
        assert_eq!(map_device_type("tablet"), DeviceCategory::Tablet);

        let p = parse_battery_reading(62, false);
        let r = p.report().unwrap();
        assert_eq!(r.primary_percentage(), Some(62.0));
        assert_eq!(r.cells[0].charging, ChargingState::Discharging);
        assert_eq!(r.source, ReadSource::GsConnect);

        assert!(parse_battery_reading(-1, false).is_stub());
    }
}
