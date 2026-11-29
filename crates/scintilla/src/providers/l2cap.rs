// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Async Linux `AF_BLUETOOTH` (`BTPROTO_L2CAP`) client helpers.
//!
//! Used by proprietary Bluetooth protocols on Classic BR/EDR L2CAP channels (such as Apple
//! AirPods / Beats AACP on PSM `0x1001`). Drivers use
//! [`crate::providers::bt_socket::with_l2cap`] to keep the channel open for a conversation.

use std::time::{Duration, Instant};

use crate::error::Result;
pub use crate::providers::bt_socket::{BtSocket, with_l2cap};

/// Sends `requests` in order over L2CAP `psm` to `mac`, then returns the first packet `accept`
/// approves within `timeout`.
pub async fn l2cap_exchange<F>(
    mac: [u8; 6],
    psm: u16,
    requests: Vec<Vec<u8>>,
    timeout: Duration,
    accept: F,
) -> Result<Vec<u8>>
where
    F: Fn(&[u8]) -> bool + Send + 'static,
{
    with_l2cap(mac, psm, timeout, move |sock| {
        for req in &requests {
            sock.send(req)?;
        }
        sock.recv_packet_until(Instant::now() + timeout, |pkt| {
            accept(pkt).then(|| pkt.to_vec())
        })
    })
    .await
}
