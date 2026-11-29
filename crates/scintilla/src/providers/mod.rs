// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Standardized OS and protocol providers.

#[cfg(feature = "bluez")]
pub mod bluez;
#[cfg(any(feature = "rfcomm", feature = "l2cap"))]
pub mod bt_socket;
#[cfg(feature = "gsconnect")]
pub mod gsconnect;
#[cfg(feature = "hidraw")]
pub mod hidraw;
#[cfg(feature = "kdeconnect")]
pub mod kdeconnect;
#[cfg(feature = "l2cap")]
pub mod l2cap;
#[cfg(feature = "nut")]
pub mod nut;
#[cfg(feature = "rfcomm")]
pub mod rfcomm;
#[cfg(feature = "sysfs")]
pub mod sysfs;
#[cfg(feature = "upower")]
pub mod upower;
