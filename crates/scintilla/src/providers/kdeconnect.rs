// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Async KDE Connect D-Bus provider (`org.kde.kdeconnect`) via `zbus`.
//!
//! Discovers reachable paired devices (phones, tablets, laptops) over Wi-Fi on
//! the session D-Bus and reads their `/modules/kdeconnect/devices/<id>/battery`
//! sub-object (`charge`, `isCharging`, and event-driven `refreshed` signal).

use zbus::{Connection, proxy};

use crate::model::{
    BatteryReport, ChargingState, DeviceAddress, DeviceCategory, PowerState, RawObservation,
    ReadSource, Transport, UnavailableReason,
};

#[proxy(
    interface = "org.kde.kdeconnect.daemon",
    default_service = "org.kde.kdeconnect",
    default_path = "/modules/kdeconnect"
)]
trait KdeConnectDaemon {
    /// Returns device IDs. `(only_reachable, only_paired)`.
    ///
    /// KDE Connect exports Qt-style camelCase names; zbus would otherwise ask for `Devices`.
    #[zbus(name = "devices")]
    fn devices(&self, only_reachable: bool, only_paired: bool) -> zbus::Result<Vec<String>>;
}

#[proxy(
    interface = "org.kde.kdeconnect.device",
    default_service = "org.kde.kdeconnect"
)]
trait KdeConnectDevice {
    #[zbus(property, name = "name")]
    fn name(&self) -> zbus::Result<String>;
    #[zbus(property, name = "type")]
    fn device_type(&self) -> zbus::Result<String>;
    #[zbus(property, name = "isReachable")]
    fn is_reachable(&self) -> zbus::Result<bool>;
    #[zbus(property, name = "isPaired")]
    fn is_paired(&self) -> zbus::Result<bool>;
    #[zbus(name = "hasPlugin")]
    fn has_plugin(&self, name: &str) -> zbus::Result<bool>;
}

#[proxy(
    interface = "org.kde.kdeconnect.device.battery",
    default_service = "org.kde.kdeconnect"
)]
trait KdeConnectBattery {
    #[zbus(property, name = "charge")]
    fn charge(&self) -> zbus::Result<i32>;
    #[zbus(property, name = "isCharging")]
    fn is_charging(&self) -> zbus::Result<bool>;
}

/// Discovers reachable paired KDE Connect devices on the session D-Bus.
pub(crate) async fn discover(conn: &Connection) -> Vec<RawObservation> {
    let Ok(daemon) = KdeConnectDaemonProxy::new(conn).await else {
        return Vec::new();
    };
    let Ok(ids) = daemon.devices(true, true).await else {
        return Vec::new();
    };

    let mut observations = Vec::new();
    for id in ids {
        if let Some(obs) = read_device(conn, &id).await {
            observations.push(obs);
        }
    }
    observations
}

async fn read_device(conn: &Connection, id: &str) -> Option<RawObservation> {
    let dev_path = format!("/modules/kdeconnect/devices/{id}");
    let dev = KdeConnectDeviceProxy::builder(conn)
        .path(dev_path.as_str())
        .ok()?
        .build()
        .await
        .ok()?;

    if !dev.is_reachable().await.unwrap_or(false) || !dev.is_paired().await.unwrap_or(false) {
        return None;
    }

    let name = dev.name().await.ok().filter(|s| !s.trim().is_empty());
    let dev_type = dev.device_type().await.unwrap_or_default();
    let category = map_device_type(&dev_type);

    let has_battery = dev.has_plugin("kdeconnect_battery").await.unwrap_or(true);

    let power = if has_battery {
        read_battery(conn, id).await
    } else {
        PowerState::Unavailable {
            reason: UnavailableReason::UnsupportedProtocol,
        }
    };

    Some(RawObservation {
        addresses: vec![DeviceAddress::KdeConnectId(id.to_string())],
        name,
        vendor: None,
        model: None,
        vendor_id: None,
        product_id: None,
        category,
        transport: Transport::Network,
        power,
    })
}

async fn read_battery(conn: &Connection, id: &str) -> PowerState {
    let bat_path = format!("/modules/kdeconnect/devices/{id}/battery");
    let Ok(builder) = KdeConnectBatteryProxy::builder(conn).path(bat_path.as_str()) else {
        return PowerState::Unavailable {
            reason: UnavailableReason::UnsupportedProtocol,
        };
    };
    let Ok(bat) = builder.build().await else {
        return PowerState::Unavailable {
            reason: UnavailableReason::UnsupportedProtocol,
        };
    };

    let Ok(charge) = bat.charge().await else {
        return PowerState::Unavailable {
            reason: UnavailableReason::UnsupportedProtocol,
        };
    };
    let is_charging = bat.is_charging().await.unwrap_or(false);
    parse_battery_reading(charge, is_charging)
}

/// Converts raw KDE Connect `(charge, is_charging)` values into a [`PowerState`].
#[must_use]
pub fn parse_battery_reading(charge: i32, is_charging: bool) -> PowerState {
    if !(0..=100).contains(&charge) {
        return PowerState::Unavailable {
            reason: UnavailableReason::UnsupportedProtocol,
        };
    }
    let charging = if is_charging {
        if charge == 100 {
            ChargingState::Full
        } else {
            ChargingState::Charging
        }
    } else {
        ChargingState::Discharging
    };
    PowerState::Available(BatteryReport::single(
        charge as f32,
        charging,
        ReadSource::KdeConnect,
    ))
}

/// Maps KDE Connect's `type` string (`"phone"`, `"tablet"`, `"laptop"`, `"desktop"`, `"tv"`)
/// to [`DeviceCategory`].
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
    fn maps_kdeconnect_types_and_battery() {
        assert_eq!(map_device_type("phone"), DeviceCategory::Phone);
        assert_eq!(map_device_type("tablet"), DeviceCategory::Tablet);
        assert_eq!(map_device_type("laptop"), DeviceCategory::Laptop);
        assert_eq!(map_device_type("desktop"), DeviceCategory::Unknown);

        let p = parse_battery_reading(84, true);
        let r = p.report().unwrap();
        assert_eq!(r.primary_percentage(), Some(84.0));
        assert_eq!(r.cells[0].charging, ChargingState::Charging);
        assert_eq!(r.source, ReadSource::KdeConnect);

        let full = parse_battery_reading(100, true);
        assert_eq!(
            full.report().unwrap().cells[0].charging,
            ChargingState::Full
        );

        assert!(parse_battery_reading(-1, false).is_stub());
    }
}
