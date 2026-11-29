// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Modular proprietary vendor drivers ("Hall of Shame").
//!
//! Each vendor lives in its own self-contained, feature-gated module. Adding a
//! new vendor requires implementing either [`HidVendorDriver`] or
//! [`BluetoothVendorDriver`] and registering it in [`hid_drivers`] /
//! [`bluetooth_drivers`].

#[cfg(feature = "vendor-apple-airpods")]
pub mod apple_airpods;
#[cfg(feature = "vendor-asus-rog")]
pub mod asus_rog;
#[cfg(feature = "vendor-audeze")]
pub mod audeze;
#[cfg(feature = "vendor-bose")]
pub mod bose;
#[cfg(feature = "vendor-compx")]
pub mod compx;
#[cfg(feature = "vendor-corsair")]
pub mod corsair;
#[cfg(feature = "vendor-endgame-gear")]
pub mod endgame_gear;
#[cfg(feature = "vendor-epos")]
pub mod epos;
#[cfg(feature = "vendor-glorious")]
pub mod glorious;
#[cfg(feature = "vendor-huawei-freebuds")]
pub mod huawei_freebuds;
#[cfg(feature = "vendor-hyperx")]
pub mod hyperx;
#[cfg(feature = "vendor-jabra")]
pub mod jabra;
#[cfg(feature = "vendor-keychron")]
pub mod keychron;
#[cfg(feature = "vendor-logitech")]
pub mod logitech;
#[cfg(feature = "vendor-nothing-ear")]
pub mod nothing_ear;
#[cfg(feature = "vendor-nuphy")]
pub mod nuphy;
#[cfg(feature = "vendor-oneplus-buds")]
pub mod oneplus_buds;
#[cfg(feature = "vendor-pixel-buds")]
pub mod pixel_buds;
#[cfg(feature = "vendor-pulsar")]
pub mod pulsar;
#[cfg(feature = "vendor-razer")]
pub mod razer;
#[cfg(feature = "vendor-samsung-buds")]
pub mod samsung_buds;
#[cfg(feature = "vendor-sony-audio")]
pub mod sony_audio;
#[cfg(feature = "vendor-sony-hid")]
pub mod sony_hid;
#[cfg(feature = "vendor-soundcore")]
pub mod soundcore;
#[cfg(feature = "vendor-steelseries")]
pub mod steelseries;

use std::future::Future;
use std::pin::Pin;

#[cfg(any(feature = "bluez", all(feature = "hidraw", feature = "sysfs")))]
use crate::model::PowerState;

/// Boxed async future alias for dyn-compatible driver traits.
pub type BoxFuture<'a, T> = Pin<Box<dyn Future<Output = T> + Send + 'a>>;

/// What a vendor driver learned about the peripheral behind a receiver, independent of
/// whether its battery could be read (e.g. "Keychron M6" behind a "Keychron Link-KM").
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct VendorIdentity {
    /// Product name of the paired peripheral.
    pub name: String,
    /// Peripheral category.
    pub category: crate::model::DeviceCategory,
    /// `false` when the receiver knows the peripheral but it is asleep or out of range.
    pub connected: bool,
}

/// Async driver for a proprietary USB/2.4 GHz HID peripheral accessed via `/dev/hidraw*`.
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
pub trait HidVendorDriver: Send + Sync {
    /// Human-readable driver identifier (e.g. `"keychron"`).
    fn id(&self) -> &'static str;

    /// Returns `true` if this driver handles the given `hidraw` device.
    fn matches(&self, info: &crate::providers::sysfs::HidrawDeviceInfo) -> bool;

    /// Queries battery telemetry asynchronously over `hidraw`.
    fn read_power<'a>(
        &'a self,
        info: &'a crate::providers::sysfs::HidrawDeviceInfo,
        dev: &'a crate::providers::hidraw::HidrawDevice,
    ) -> BoxFuture<'a, Option<PowerState>>;

    /// Identifies the peripheral behind a receiver so a device whose battery cannot be read
    /// still shows under its own name. Defaults to `None`.
    fn identify<'a>(
        &'a self,
        _info: &'a crate::providers::sysfs::HidrawDeviceInfo,
        _dev: &'a crate::providers::hidraw::HidrawDevice,
    ) -> BoxFuture<'a, Option<VendorIdentity>> {
        Box::pin(async { None })
    }
}

/// Async driver for a proprietary Bluetooth device (passive BLE advertisements, RFCOMM, or L2CAP).
#[cfg(feature = "bluez")]
pub trait BluetoothVendorDriver: Send + Sync {
    /// Human-readable driver identifier (e.g. `"apple-airpods"`).
    fn id(&self) -> &'static str;

    /// Returns `true` if this driver applies to the connected BlueZ device snapshot.
    fn matches(&self, snap: &crate::providers::bluez::BluezDeviceSnapshot) -> bool;

    /// Queries or decodes battery telemetry asynchronously.
    fn read_power<'a>(
        &'a self,
        snap: &'a crate::providers::bluez::BluezDeviceSnapshot,
    ) -> BoxFuture<'a, Option<PowerState>>;
}

/// Returns all compiled-in HID vendor drivers.
#[cfg(all(feature = "hidraw", feature = "sysfs"))]
#[must_use]
pub fn hid_drivers() -> Vec<Box<dyn HidVendorDriver>> {
    vec![
        #[cfg(feature = "vendor-keychron")]
        Box::new(keychron::KeychronDriver),
        #[cfg(feature = "vendor-logitech")]
        Box::new(logitech::LogitechHidppDriver),
        #[cfg(feature = "vendor-razer")]
        Box::new(razer::RazerDriver),
        #[cfg(feature = "vendor-corsair")]
        Box::new(corsair::CorsairDriver),
        #[cfg(feature = "vendor-steelseries")]
        Box::new(steelseries::SteelSeriesDriver),
        #[cfg(feature = "vendor-hyperx")]
        Box::new(hyperx::HyperXDriver),
        #[cfg(feature = "vendor-jabra")]
        Box::new(jabra::JabraDriver),
        #[cfg(feature = "vendor-epos")]
        Box::new(epos::EposDriver),
        #[cfg(feature = "vendor-audeze")]
        Box::new(audeze::AudezeDriver),
        #[cfg(feature = "vendor-sony-hid")]
        Box::new(sony_hid::SonyHidDriver),
        #[cfg(feature = "vendor-compx")]
        Box::new(compx::CompXDriver),
        #[cfg(feature = "vendor-glorious")]
        Box::new(glorious::GloriousDriver),
        #[cfg(feature = "vendor-asus-rog")]
        Box::new(asus_rog::AsusRogDriver),
        #[cfg(feature = "vendor-endgame-gear")]
        Box::new(endgame_gear::EndgameGearDriver),
        #[cfg(feature = "vendor-pulsar")]
        Box::new(pulsar::PulsarDriver),
        #[cfg(feature = "vendor-nuphy")]
        Box::new(nuphy::NuphyDriver),
    ]
}

/// Returns all compiled-in Bluetooth vendor drivers.
#[cfg(feature = "bluez")]
#[must_use]
pub fn bluetooth_drivers() -> Vec<Box<dyn BluetoothVendorDriver>> {
    vec![
        #[cfg(feature = "vendor-apple-airpods")]
        Box::new(apple_airpods::AppleAirPodsDriver),
        #[cfg(feature = "vendor-sony-audio")]
        Box::new(sony_audio::SonyAudioDriver),
        #[cfg(feature = "vendor-samsung-buds")]
        Box::new(samsung_buds::SamsungBudsDriver),
        #[cfg(feature = "vendor-bose")]
        Box::new(bose::BoseBmapDriver),
        #[cfg(feature = "vendor-soundcore")]
        Box::new(soundcore::SoundcoreDriver),
        #[cfg(feature = "vendor-nothing-ear")]
        Box::new(nothing_ear::NothingEarDriver),
        #[cfg(feature = "vendor-pixel-buds")]
        Box::new(pixel_buds::PixelBudsDriver),
        #[cfg(feature = "vendor-oneplus-buds")]
        Box::new(oneplus_buds::OnePlusBudsDriver),
        #[cfg(feature = "vendor-huawei-freebuds")]
        Box::new(huawei_freebuds::HuaweiFreeBudsDriver),
    ]
}
