// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Top-level async [`Manager`] orchestrating discovery, oneshot reads, and reactive watches.

use std::collections::HashMap;
use std::str::FromStr;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use tokio::sync::mpsc;

use crate::correlate::{correlate, deduplicate_by_accuracy};
use crate::error::{Error, Result};
use crate::model::{
    Device, DeviceAddress, PowerState, RawObservation, ReadSource, UnavailableReason,
};
use crate::watch::{BatteryWatch, WatchEvent, WatchMode, WatchStrategy};

/// Configuration for [`Manager`].
#[derive(Debug, Clone)]
pub struct ManagerConfig {
    /// Whether to include connected devices whose battery cannot be read as stubs.
    /// Defaults to `true`.
    pub include_stubs: bool,
    /// Whether to actively probe `hidraw` / RFCOMM / L2CAP vendor drivers when standard
    /// OS sources (`sysfs`, `UPower`, `BlueZ`) did not report a battery.
    /// Defaults to `true`.
    pub enable_vendor_probing: bool,
    /// Network UPS Tools (`upsd`) `(host, port)` endpoints to query when the `nut` feature
    /// is enabled. Defaults to `[("127.0.0.1", 3493)]`.
    pub nut_servers: Vec<(String, u16)>,
    /// How long a vendor-protocol reading is reused by [`Manager::devices`] before the
    /// device is asked again. Active probes open Bluetooth connections and write to USB
    /// receivers, so a UI polling every few seconds must not repeat them each time.
    /// Targeted reads ([`Manager::device_by_address`], watches) always ask the device.
    /// Defaults to 120 s; `Duration::ZERO` disables the cache.
    pub vendor_cache_ttl: Duration,
    /// Upper bound for probing one physical device with vendor drivers. Defaults to 6 s.
    pub probe_timeout: Duration,
    /// Whether to merge cross-transport duplicates (e.g. a phone reported by both Bluetooth and
    /// KDE Connect / GSConnect) by picking the more accurate battery source.
    ///
    /// Defaults to `false` so callers receive every transport option and can inspect them or
    /// call [`crate::deduplicate_by_accuracy`] explicitly.
    pub deduplicate_by_accuracy: bool,
}

impl Default for ManagerConfig {
    fn default() -> Self {
        Self {
            include_stubs: true,
            enable_vendor_probing: true,
            nut_servers: vec![("127.0.0.1".to_string(), 3493)],
            vendor_cache_ttl: Duration::from_secs(120),
            probe_timeout: Duration::from_secs(6),
            deduplicate_by_accuracy: false,
        }
    }
}

/// What a probe of one physical device returned (cached between discoveries).
#[derive(Debug, Clone)]
#[cfg_attr(
    not(any(feature = "bluez", all(feature = "sysfs", feature = "hidraw"))),
    allow(dead_code)
)]
struct ProbeResult {
    at: Instant,
    observations: Vec<RawObservation>,
}

type ProbeCache = Arc<Mutex<HashMap<String, ProbeResult>>>;

/// Async entry point for connected device discovery, oneshot battery reads,
/// and reactive [`BatteryWatch`] subscriptions.
#[derive(Clone)]
pub struct Manager {
    config: ManagerConfig,
    #[cfg(any(feature = "upower", feature = "bluez"))]
    dbus: Option<zbus::Connection>,
    #[cfg(any(feature = "kdeconnect", feature = "gsconnect"))]
    session_dbus: Option<zbus::Connection>,
    cache: ProbeCache,
}

/// Which devices a discovery pass is for: everything, or only devices with these addresses
/// (vendor probes are then limited to matching devices and bypass the cache).
#[derive(Clone, Copy)]
struct Scope<'a>(Option<&'a [DeviceAddress]>);

impl Scope<'_> {
    #[allow(dead_code)]
    fn wants(&self, addresses: &[DeviceAddress]) -> bool {
        self.0.is_none_or(|query| {
            query
                .iter()
                .any(|q| addresses.iter().any(|a| a.matches(q) || q.matches(a)))
        })
    }

    #[allow(dead_code)]
    fn is_full(&self) -> bool {
        self.0.is_none()
    }

    #[allow(dead_code)]
    fn has(&self, pred: impl Fn(&DeviceAddress) -> bool) -> bool {
        self.0.is_none_or(|query| query.iter().any(pred))
    }
}

impl Manager {
    /// Creates a new async [`Manager`] with default configuration.
    pub async fn new() -> Result<Self> {
        Self::with_config(ManagerConfig::default()).await
    }

    /// Creates a new async [`Manager`] with explicit [`ManagerConfig`].
    pub async fn with_config(config: ManagerConfig) -> Result<Self> {
        #[cfg(any(feature = "upower", feature = "bluez"))]
        let dbus = zbus::Connection::system().await.ok();
        #[cfg(any(feature = "kdeconnect", feature = "gsconnect"))]
        let session_dbus = zbus::Connection::session().await.ok();

        Ok(Self {
            config,
            #[cfg(any(feature = "upower", feature = "bluez"))]
            dbus,
            #[cfg(any(feature = "kdeconnect", feature = "gsconnect"))]
            session_dbus,
            cache: Arc::default(),
        })
    }

    /// Forgets cached vendor-protocol readings, e.g. right after udev rules were installed.
    pub fn clear_cache(&self) {
        if let Ok(mut cache) = self.cache.lock() {
            cache.clear();
        }
    }

    /// Performs a oneshot discovery across all enabled standard and vendor providers,
    /// returning correlated [`Device`] records (including stubs when `include_stubs` is true).
    ///
    /// Cross-transport duplicates (such as Bluetooth + KDE Connect for the same phone) are
    /// returned separately unless [`ManagerConfig::deduplicate_by_accuracy`] is `true`.
    pub async fn devices(&self) -> Result<Vec<Device>> {
        let mut devices = correlate(self.collect(Scope(None)).await);
        if self.config.deduplicate_by_accuracy {
            devices = deduplicate_by_accuracy(devices);
        }
        if !self.config.include_stubs {
            devices.retain(|d| !d.power.is_stub());
        }
        Ok(devices)
    }

    #[allow(unused_variables, unused_mut)]
    async fn collect(&self, scope: Scope<'_>) -> Vec<RawObservation> {
        let mut observations: Vec<RawObservation> = Vec::new();

        // 1. Standardized kernel sysfs power supplies (cheap, always read).
        #[cfg(feature = "sysfs")]
        observations.extend(crate::providers::sysfs::discover_power_supplies().await);

        // 2. Standardized UPower D-Bus.
        #[cfg(feature = "upower")]
        if let Some(ref conn) = self.dbus {
            observations.extend(crate::providers::upower::discover(conn).await);
        }

        // 3. BlueZ (Device1 stubs + Battery1 + GATT BAS), then Bluetooth vendor modules.
        #[cfg(feature = "bluez")]
        if let Some(ref conn) = self.dbus {
            let snapshots = crate::providers::bluez::discover(conn).await;
            observations.extend(self.probe_bluetooth(snapshots, scope).await);
        }

        // 4. Standard USB HID Power Page + HID vendor quirks, then connected HID stubs. Vendor
        //    observations go first so a paired peripheral's own name (e.g. "Keychron M6") wins
        //    over the receiver's generic product string when merged.
        #[cfg(feature = "sysfs")]
        {
            let hidraw_list = crate::providers::sysfs::enumerate_hidraw_devices().await;

            #[cfg(feature = "hidraw")]
            if self.config.enable_vendor_probing {
                observations.extend(self.probe_hid(&hidraw_list, scope).await);
            }

            if self.config.include_stubs {
                observations
                    .extend(crate::providers::sysfs::discover_hid_stubs(&hidraw_list).await);
            }
        }

        // 5. Desktop / Wi-Fi bridges. Phones merge with their Bluetooth entry by name, so a
        //    scope with a Bluetooth address also reads these.
        #[cfg(feature = "kdeconnect")]
        if let Some(ref conn) = self.session_dbus
            && scope.has(|a| {
                matches!(
                    a,
                    DeviceAddress::KdeConnectId(_) | DeviceAddress::BluetoothMac(_)
                )
            })
        {
            observations.extend(crate::providers::kdeconnect::discover(conn).await);
        }
        #[cfg(feature = "gsconnect")]
        if let Some(ref conn) = self.session_dbus
            && scope.has(|a| {
                matches!(
                    a,
                    DeviceAddress::GsConnectId(_) | DeviceAddress::BluetoothMac(_)
                )
            })
        {
            observations.extend(crate::providers::gsconnect::discover(conn).await);
        }

        // 6. Network UPS Tools (upsd TCP).
        #[cfg(feature = "nut")]
        if !self.config.nut_servers.is_empty()
            && scope.has(|a| matches!(a, DeviceAddress::NutUps { .. }))
        {
            observations.extend(crate::providers::nut::discover(&self.config.nut_servers).await);
        }

        observations
    }

    #[cfg_attr(
        not(any(feature = "bluez", all(feature = "sysfs", feature = "hidraw"))),
        allow(dead_code)
    )]
    fn cached(&self, key: &str) -> Option<Vec<RawObservation>> {
        let ttl = self.config.vendor_cache_ttl;
        let cache = self.cache.lock().ok()?;
        let hit = cache.get(key)?;
        (hit.at.elapsed() < ttl).then(|| hit.observations.clone())
    }

    #[cfg_attr(
        not(any(feature = "bluez", all(feature = "sysfs", feature = "hidraw"))),
        allow(dead_code)
    )]
    fn store(&self, key: String, observations: &[RawObservation]) {
        // Never cache "needs permission": it changes the moment the user installs the rule.
        let permission = observations.iter().any(|o| {
            matches!(
                o.power,
                PowerState::Unavailable {
                    reason: UnavailableReason::PermissionDenied { .. }
                }
            )
        });
        if permission || self.config.vendor_cache_ttl.is_zero() {
            return;
        }
        if let Ok(mut cache) = self.cache.lock() {
            cache.insert(
                key,
                ProbeResult {
                    at: Instant::now(),
                    observations: observations.to_vec(),
                },
            );
        }
    }

    #[cfg(feature = "bluez")]
    async fn probe_bluetooth(
        &self,
        snapshots: Vec<crate::providers::bluez::BluezDeviceSnapshot>,
        scope: Scope<'_>,
    ) -> Vec<RawObservation> {
        let drivers: Arc<Vec<Box<dyn crate::vendors::BluetoothVendorDriver>>> =
            Arc::new(crate::vendors::bluetooth_drivers());
        let mut out = Vec::new();
        let mut tasks = tokio::task::JoinSet::new();

        for snap in snapshots {
            let obs = snap.observation.clone();
            let needs_vendor = self.config.enable_vendor_probing
                && scope.wants(&obs.addresses)
                && (obs.power.is_stub() || obs.power.report().is_some_and(|r| r.cells.len() == 1))
                && drivers.iter().any(|d| d.matches(&snap));
            if !needs_vendor {
                out.push(obs);
                continue;
            }
            let key = format!("bt:{}", DeviceAddress::format_mac(snap.mac));
            if scope.is_full()
                && let Some(mut hit) = self.cached(&key)
            {
                out.append(&mut hit);
                continue;
            }
            let drivers = Arc::clone(&drivers);
            let timeout = self.config.probe_timeout;
            tasks.spawn(async move {
                let mut obs = snap.observation.clone();
                let probe = async {
                    for driver in drivers.iter().filter(|d| d.matches(&snap)) {
                        if let Some(power) = driver.read_power(&snap).await {
                            // Upgrade a stub, or a single cell to richer multi-cell data.
                            if obs.power.is_stub()
                                || power.report().is_some_and(|r| r.cells.len() > 1)
                            {
                                return Some(power);
                            }
                        }
                    }
                    None
                };
                if let Ok(Some(power)) = tokio::time::timeout(timeout, probe).await {
                    obs.power = power;
                }
                (key, obs)
            });
        }
        while let Some(joined) = tasks.join_next().await {
            if let Ok((key, obs)) = joined {
                self.store(key, std::slice::from_ref(&obs));
                out.push(obs);
            }
        }
        out
    }

    #[cfg(all(feature = "sysfs", feature = "hidraw"))]
    async fn probe_hid(
        &self,
        hidraw_list: &[crate::providers::sysfs::HidrawDeviceInfo],
        scope: Scope<'_>,
    ) -> Vec<RawObservation> {
        // Group interfaces by physical device: each device is probed once, its nodes in order.
        let mut groups: Vec<(String, Vec<crate::providers::sysfs::HidrawDeviceInfo>)> = Vec::new();
        for info in hidraw_list {
            // A kernel driver already registered a power_supply: sysfs reports it.
            if info.has_kernel_battery
                || !scope.wants(&crate::providers::sysfs::hid_addresses(info))
            {
                continue;
            }
            let key = info.physical_key();
            match groups.iter_mut().find(|(k, _)| *k == key) {
                Some((_, nodes)) => nodes.push(info.clone()),
                None => groups.push((key, vec![info.clone()])),
            }
        }

        let drivers: Arc<Vec<Box<dyn crate::vendors::HidVendorDriver>>> =
            Arc::new(crate::vendors::hid_drivers());
        let mut out = Vec::new();
        let mut tasks = tokio::task::JoinSet::new();
        for (key, nodes) in groups {
            let key = format!("hid:{key}");
            if scope.is_full()
                && let Some(mut hit) = self.cached(&key)
            {
                out.append(&mut hit);
                continue;
            }
            let drivers = Arc::clone(&drivers);
            let timeout = self.config.probe_timeout;
            tasks.spawn(async move {
                let found = tokio::time::timeout(timeout, probe_hid_device(&drivers, &nodes))
                    .await
                    .unwrap_or_default();
                (key, found)
            });
        }
        while let Some(joined) = tasks.join_next().await {
            if let Ok((key, found)) = joined {
                self.store(key, &found);
                out.extend(found);
            }
        }
        out
    }

    /// Performs a oneshot lookup for a specific connected device by [`DeviceAddress`].
    ///
    /// Only devices matching `address` are actively probed, and the vendor cache is bypassed.
    pub async fn device_by_address(&self, address: &DeviceAddress) -> Result<Option<Device>> {
        self.device_matching(std::slice::from_ref(address), address)
            .await
    }

    async fn device_matching(
        &self,
        scope: &[DeviceAddress],
        address: &DeviceAddress,
    ) -> Result<Option<Device>> {
        let mut devices = correlate(self.collect(Scope(Some(scope))).await);
        if self.config.deduplicate_by_accuracy {
            devices = deduplicate_by_accuracy(devices);
        }
        Ok(devices.into_iter().find(|d| d.matches_address(address)))
    }

    /// Performs a oneshot battery read for a connected device by [`DeviceAddress`].
    ///
    /// Returns `Ok(None)` if no connected device matches `address`, or
    /// `Ok(Some(PowerState::Unavailable { .. }))` if the device is connected as a stub.
    pub async fn power_by_address(&self, address: &DeviceAddress) -> Result<Option<PowerState>> {
        Ok(self.device_by_address(address).await?.map(|d| d.power))
    }

    /// Convenience oneshot battery read parsing `id` as a [`DeviceAddress`]
    /// (e.g. `"AA:BB:CC:DD:EE:FF"`, `"/dev/hidraw3"`, `"/sys/class/power_supply/BAT0"`,
    /// or `"usb:3434:d030"`).
    pub async fn power_by_id(&self, id: &str) -> Result<Option<PowerState>> {
        let addr = DeviceAddress::from_str(id)?;
        self.power_by_address(&addr).await
    }

    /// Starts a reactive [`BatteryWatch`] for the device matching `address` using `mode`.
    ///
    /// - [`WatchMode::Auto`]: uses native D-Bus push events when supported and falls back
    ///   to polling at `poll_interval` only when necessary.
    /// - [`WatchMode::EventOnly`]: uses native push events only; returns
    ///   [`Error::Unsupported`] if the device requires polling.
    /// - [`WatchMode::PollingOnly`]: forces periodic polling at the requested interval.
    ///
    /// Every refresh re-reads only the watched device (other devices are never probed), and
    /// event-driven watches only react to signals from the device's own D-Bus objects.
    /// Dropping the returned [`BatteryWatch`] immediately cancels all background work.
    pub async fn watch_device(
        &self,
        address: DeviceAddress,
        mode: WatchMode,
    ) -> Result<BatteryWatch> {
        let initial = self.device_by_address(&address).await?;
        let strategy = self.choose_watch_strategy(initial.as_ref(), mode)?;

        let (tx, rx) = mpsc::channel(32);
        let manager = self.clone();

        let join = tokio::spawn(async move {
            let mut state = WatchState {
                address,
                scope: Vec::new(),
                last_power: None,
            };

            if let Some(dev) = initial {
                state.scope.clone_from(&dev.addresses);
                state.last_power = Some(dev.power.clone());
                let power = dev.power.clone();
                if tx
                    .send(WatchEvent::Updated {
                        device: Box::new(dev),
                        power,
                    })
                    .await
                    .is_err()
                {
                    return;
                }
            } else {
                state.scope = vec![state.address.clone()];
            }

            match strategy {
                WatchStrategy::EventDriven => {
                    let is_session_source = state
                        .last_power
                        .as_ref()
                        .and_then(PowerState::report)
                        .is_some_and(|r| {
                            matches!(r.source, ReadSource::KdeConnect | ReadSource::GsConnect)
                        });
                    if is_session_source {
                        #[cfg(any(feature = "kdeconnect", feature = "gsconnect"))]
                        if let Err(err) = run_session_dbus_watch(&manager, &mut state, &tx).await {
                            let _ = tx.send(WatchEvent::Error(err)).await;
                        }
                    } else {
                        #[cfg(any(feature = "upower", feature = "bluez"))]
                        if let Err(err) = run_dbus_watch(&manager, &mut state, &tx).await {
                            let _ = tx.send(WatchEvent::Error(err)).await;
                        }
                    }
                }
                WatchStrategy::Polling(interval) => {
                    run_polling_watch(&manager, &mut state, interval, &tx).await;
                }
            }
        });

        Ok(BatteryWatch::new(rx, join.abort_handle(), strategy))
    }

    /// Convenience wrapper around [`Self::watch_device`] accepting a string address.
    pub async fn watch_id(&self, id: &str, mode: WatchMode) -> Result<BatteryWatch> {
        let addr = DeviceAddress::from_str(id)?;
        self.watch_device(addr, mode).await
    }

    fn choose_watch_strategy(
        &self,
        initial: Option<&Device>,
        mode: WatchMode,
    ) -> Result<WatchStrategy> {
        let source = initial
            .and_then(|dev| dev.power.report())
            .map(|r| &r.source);
        #[cfg(any(feature = "upower", feature = "bluez"))]
        let system_events = self.dbus.is_some()
            && source.is_some_and(|s| {
                matches!(
                    s,
                    ReadSource::UPower | ReadSource::BluezBattery1 | ReadSource::BleGattBas
                )
            });
        #[cfg(not(any(feature = "upower", feature = "bluez")))]
        let system_events = false;
        #[cfg(any(feature = "kdeconnect", feature = "gsconnect"))]
        let session_events = self.session_dbus.is_some()
            && source.is_some_and(|s| matches!(s, ReadSource::KdeConnect | ReadSource::GsConnect));
        #[cfg(not(any(feature = "kdeconnect", feature = "gsconnect")))]
        let session_events = false;
        let _ = source;
        let supports_events = system_events || session_events;

        match mode {
            WatchMode::Auto { poll_interval } => {
                if supports_events {
                    Ok(WatchStrategy::EventDriven)
                } else {
                    Ok(WatchStrategy::Polling(
                        poll_interval.max(Duration::from_secs(1)),
                    ))
                }
            }
            WatchMode::EventOnly => {
                if supports_events {
                    Ok(WatchStrategy::EventDriven)
                } else {
                    Err(Error::Unsupported(
                        "device does not support event-driven battery updates",
                    ))
                }
            }
            WatchMode::PollingOnly(interval) => {
                Ok(WatchStrategy::Polling(interval.max(Duration::from_secs(1))))
            }
        }
    }
}

/// Probes one physical HID device: its nodes in order, stopping at the first battery read.
#[cfg(all(feature = "sysfs", feature = "hidraw"))]
async fn probe_hid_device(
    drivers: &[Box<dyn crate::vendors::HidVendorDriver>],
    nodes: &[crate::providers::sysfs::HidrawDeviceInfo],
) -> Vec<RawObservation> {
    use crate::model::Transport;

    // Best stub so far (permission > asleep > unsupported) and what the receiver told us about
    // its peripheral; applied to whatever is returned.
    let mut best: Option<RawObservation> = None;
    let mut identity: Option<crate::vendors::VendorIdentity> = None;
    let rank = |o: &RawObservation| match &o.power {
        PowerState::Unavailable {
            reason: UnavailableReason::PermissionDenied { .. },
        } => 3,
        PowerState::Unavailable {
            reason: UnavailableReason::DeviceAsleep,
        } => 2,
        _ => 1,
    };
    let finish = |mut obs: RawObservation, identity: &Option<crate::vendors::VendorIdentity>| {
        if let Some(id) = identity {
            obs.name = Some(id.name.clone());
            obs.category = id.category;
            if !id.connected
                && matches!(
                    obs.power,
                    PowerState::Unavailable {
                        reason: UnavailableReason::UnsupportedProtocol
                    }
                )
            {
                obs.power = PowerState::Unavailable {
                    reason: UnavailableReason::DeviceAsleep,
                };
            }
        }
        obs
    };

    for info in nodes {
        let dev = crate::providers::hidraw::HidrawDevice::new(&info.dev_path);
        let observation = |power: PowerState, transport: Transport| RawObservation {
            addresses: crate::providers::sysfs::hid_addresses(info),
            name: (!info.name.is_empty()).then(|| info.name.clone()),
            vendor: None,
            model: None,
            vendor_id: Some(info.vendor_id),
            product_id: Some(info.product_id),
            category: crate::providers::sysfs::infer_category_from_name(&info.name),
            transport,
            power,
        };
        let consider = |obs: RawObservation, best: &mut Option<RawObservation>| {
            if best.as_ref().is_none_or(|b| rank(&obs) > rank(b)) {
                *best = Some(obs);
            }
        };

        // Standard USB HID Battery System / Power Device pages first.
        if info.has_usage_page(crate::providers::hidraw::HID_USAGE_PAGE_BATTERY_SYSTEM)
            || info.has_usage_page(crate::providers::hidraw::HID_USAGE_PAGE_POWER_DEVICE)
        {
            match dev.read_standard_hid_battery().await {
                Ok(Some(report)) => {
                    return vec![finish(
                        observation(PowerState::Available(report), Transport::Usb),
                        &identity,
                    )];
                }
                Err(Error::PermissionDenied { path }) => consider(
                    observation(
                        PowerState::Unavailable {
                            reason: UnavailableReason::PermissionDenied { path },
                        },
                        Transport::Usb,
                    ),
                    &mut best,
                ),
                _ => {}
            }
        }

        let Some(driver) = drivers.iter().find(|d| d.matches(info)) else {
            continue;
        };
        let transport = if info.bus_type == 0x0005 {
            Transport::BluetoothClassic
        } else {
            Transport::WirelessDongle
        };
        let power = driver.read_power(info, &dev).await;
        let permission_denied = matches!(
            power,
            Some(PowerState::Unavailable {
                reason: UnavailableReason::PermissionDenied { .. }
            })
        );
        // Ask who is behind the receiver even when the battery read worked, so the reading is
        // listed under the peripheral's name ("Keychron M6"), not the receiver's.
        if identity.is_none() && !permission_denied {
            identity = driver.identify(info, &dev).await;
        }
        if let Some(state) = power.as_ref().filter(|p| !p.is_stub()) {
            return vec![finish(observation(state.clone(), transport), &identity)];
        }
        if power.is_some() || identity.is_some() {
            consider(
                observation(
                    power.unwrap_or(PowerState::Unavailable {
                        reason: UnavailableReason::UnsupportedProtocol,
                    }),
                    transport,
                ),
                &mut best,
            );
        }
    }
    best.map(|obs| finish(obs, &identity)).into_iter().collect()
}

/// State carried by a running watch.
struct WatchState {
    address: DeviceAddress,
    /// Every address of the watched device (refreshes only probe these).
    scope: Vec<DeviceAddress>,
    last_power: Option<PowerState>,
}

/// Re-reads the watched device and emits what changed. Returns `false` once the receiver is gone.
async fn refresh(manager: &Manager, state: &mut WatchState, tx: &mpsc::Sender<WatchEvent>) -> bool {
    match manager.device_matching(&state.scope, &state.address).await {
        Ok(Some(dev)) => {
            for addr in &dev.addresses {
                if !state.scope.contains(addr) {
                    state.scope.push(addr.clone());
                }
            }
            if state.last_power.as_ref() != Some(&dev.power) {
                state.last_power = Some(dev.power.clone());
                let power = dev.power.clone();
                return tx
                    .send(WatchEvent::Updated {
                        device: Box::new(dev),
                        power,
                    })
                    .await
                    .is_ok();
            }
            true
        }
        Ok(None) => {
            if state.last_power.take().is_some() {
                return tx
                    .send(WatchEvent::Disconnected(state.address.clone()))
                    .await
                    .is_ok();
            }
            true
        }
        Err(err) => tx.send(WatchEvent::Error(err)).await.is_ok(),
    }
}

async fn run_polling_watch(
    manager: &Manager,
    state: &mut WatchState,
    interval: Duration,
    tx: &mpsc::Sender<WatchEvent>,
) {
    let mut ticker = tokio::time::interval(interval);
    ticker.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Skip);
    // First tick fires immediately; we already emitted the initial snapshot.
    ticker.tick().await;
    loop {
        ticker.tick().await;
        if !refresh(manager, state, tx).await {
            break;
        }
    }
}

/// D-Bus object paths that belong to the watched device.
#[allow(dead_code)]
fn object_paths(scope: &[DeviceAddress]) -> (Vec<String>, Vec<String>) {
    let mut exact = Vec::new();
    let mut segments = Vec::new();
    for addr in scope {
        match addr {
            DeviceAddress::UPowerPath(p) => exact.push(p.clone()),
            DeviceAddress::BluetoothMac(mac) => {
                segments.push(format!(
                    "dev_{}",
                    DeviceAddress::format_mac(*mac).replace(':', "_")
                ));
            }
            DeviceAddress::KdeConnectId(id) => {
                segments.push(format!("/modules/kdeconnect/devices/{id}"))
            }
            DeviceAddress::GsConnectId(id) => segments.push(format!("/{id}")),
            _ => {}
        }
    }
    (exact, segments)
}

#[allow(dead_code)]
fn path_is_ours(path: &str, scope: &[DeviceAddress]) -> bool {
    let (exact, segments) = object_paths(scope);
    exact.iter().any(|p| p == path) || segments.iter().any(|s| path.contains(s.as_str()))
}

#[cfg(any(feature = "upower", feature = "bluez"))]
async fn run_dbus_watch(
    manager: &Manager,
    state: &mut WatchState,
    tx: &mpsc::Sender<WatchEvent>,
) -> Result<()> {
    let Some(ref conn) = manager.dbus else {
        return Ok(());
    };

    let rule = zbus::MatchRule::builder()
        .msg_type(zbus::message::Type::Signal)
        .interface("org.freedesktop.DBus.Properties")
        .member("PropertiesChanged")
        .build()?;
    let mut stream =
        zbus::MessageStream::for_match_rule(rule, conn, std::num::NonZeroUsize::new(64)).await?;

    loop {
        let next = tokio::select! {
            () = tx.closed() => return Ok(()),
            next = futures_next(&mut stream) => next,
        };
        let Some(msg) = next else {
            return Err(Error::Unsupported("D-Bus signal stream ended"));
        };
        let Ok(msg) = msg else { continue };
        let header = msg.header();
        let Some(path) = header.path() else { continue };
        // Only this device's own UPower / BlueZ objects (RSSI updates of other devices, media
        // players, … never trigger a re-read).
        if !path_is_ours(path.as_str(), &state.scope) {
            continue;
        }
        if !refresh(manager, state, tx).await {
            return Ok(());
        }
    }
}

#[cfg(any(feature = "kdeconnect", feature = "gsconnect"))]
async fn run_session_dbus_watch(
    manager: &Manager,
    state: &mut WatchState,
    tx: &mpsc::Sender<WatchEvent>,
) -> Result<()> {
    let Some(ref conn) = manager.session_dbus else {
        return Ok(());
    };

    // KDE Connect emits `refreshed` on the battery object; GSConnect changes the `battery`
    // GAction state (`org.gtk.Actions.Changed` on the device object).
    let kdec_rule = zbus::MatchRule::builder()
        .msg_type(zbus::message::Type::Signal)
        .interface("org.kde.kdeconnect.device.battery")
        .member("refreshed")
        .build()?;
    let gsc_rule = zbus::MatchRule::builder()
        .msg_type(zbus::message::Type::Signal)
        .interface("org.gtk.Actions")
        .member("Changed")
        .build()?;

    let mut kdec_stream =
        zbus::MessageStream::for_match_rule(kdec_rule, conn, std::num::NonZeroUsize::new(32))
            .await?;
    let mut gsc_stream =
        zbus::MessageStream::for_match_rule(gsc_rule, conn, std::num::NonZeroUsize::new(32))
            .await?;

    loop {
        let msg = tokio::select! {
            () = tx.closed() => return Ok(()),
            msg = futures_next(&mut kdec_stream) => msg,
            msg = futures_next(&mut gsc_stream) => msg,
        };
        // A stream only ends when the connection is gone; stop instead of spinning.
        let Some(msg) = msg else {
            return Err(Error::Unsupported("session D-Bus signal stream ended"));
        };
        let Ok(msg) = msg else { continue };
        let ours = msg
            .header()
            .path()
            .is_some_and(|p| path_is_ours(p.as_str(), &state.scope));
        if ours && !refresh(manager, state, tx).await {
            return Ok(());
        }
    }
}

#[cfg(any(
    feature = "upower",
    feature = "bluez",
    feature = "kdeconnect",
    feature = "gsconnect"
))]
async fn futures_next(stream: &mut zbus::MessageStream) -> Option<zbus::Result<zbus::Message>> {
    use zbus::export::ordered_stream::OrderedStreamExt;
    stream.next().await
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn filters_signals_to_the_watched_device() {
        let scope = vec![
            DeviceAddress::BluetoothMac([0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF]),
            DeviceAddress::UPowerPath("/org/freedesktop/UPower/devices/mouse_dev_AA_BB".into()),
            DeviceAddress::KdeConnectId("abc".into()),
        ];
        assert!(path_is_ours(
            "/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF",
            &scope
        ));
        assert!(path_is_ours(
            "/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF/service0010/char0011",
            &scope
        ));
        assert!(path_is_ours(
            "/org/freedesktop/UPower/devices/mouse_dev_AA_BB",
            &scope
        ));
        assert!(path_is_ours(
            "/modules/kdeconnect/devices/abc/battery",
            &scope
        ));
        assert!(!path_is_ours(
            "/org/bluez/hci0/dev_11_22_33_44_55_66",
            &scope
        ));
        assert!(!path_is_ours(
            "/org/freedesktop/UPower/devices/DisplayDevice",
            &scope
        ));
    }

    #[test]
    fn scope_limits_probing() {
        let mac = DeviceAddress::BluetoothMac([1, 2, 3, 4, 5, 6]);
        let other = DeviceAddress::BluetoothMac([6, 5, 4, 3, 2, 1]);
        let scope = [mac.clone()];
        assert!(Scope(Some(&scope)).wants(std::slice::from_ref(&mac)));
        assert!(!Scope(Some(&scope)).wants(std::slice::from_ref(&other)));
        assert!(Scope(None).wants(std::slice::from_ref(&other)));
    }
}
