// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Async Linux `AF_BLUETOOTH` (`BTPROTO_RFCOMM`) client helpers.
//!
//! Used by proprietary audio vendor modules (Sony, Samsung, Bose, …) that refuse to expose
//! battery telemetry over standard GATT BAS. Most drivers use
//! [`crate::providers::bt_socket::with_rfcomm`] directly, which keeps the socket open across a
//! whole request/response conversation; [`rfcomm_exchange`] is the one-shot convenience.

use std::time::{Duration, Instant};

use crate::error::Result;
pub use crate::providers::bt_socket::{
    BtSocket, candidate_channels, rfcomm_channel_for, with_rfcomm,
};

/// Sends `request` over RFCOMM `channel` to `mac`, then returns everything received until
/// `timeout` passes or `max_response` bytes arrived.
pub async fn rfcomm_exchange(
    mac: [u8; 6],
    channel: u8,
    request: Vec<u8>,
    max_response: usize,
    timeout: Duration,
) -> Result<Vec<u8>> {
    with_rfcomm(mac, channel, timeout, move |sock| {
        if !request.is_empty() {
            sock.send(&request)?;
        }
        let deadline = Instant::now() + timeout;
        let mut buf = Vec::new();
        let mut chunk = vec![0u8; max_response.max(1)];
        while buf.len() < max_response {
            match sock.recv(&mut chunk, deadline)? {
                Some(0) | None => break,
                Some(n) => buf.extend_from_slice(&chunk[..n]),
            }
        }
        buf.truncate(max_response);
        Ok(buf)
    })
    .await
}
