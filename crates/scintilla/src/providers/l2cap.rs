// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Pure-Rust async Linux `AF_BLUETOOTH` (`BTPROTO_L2CAP`) client socket.
//!
//! Used by proprietary Bluetooth protocols that communicate over Classic BR/EDR
//! L2CAP channels (such as Apple AirPods / Beats AACP on PSM `0x1001`).

use std::time::Duration;

use crate::error::{Error, Result};

/// Sends `requests` sequentially over a Bluetooth L2CAP PSM to `mac` and reads one response packet.
pub async fn l2cap_exchange(
    mac: [u8; 6],
    psm: u16,
    requests: Vec<Vec<u8>>,
    max_response: usize,
    timeout: Duration,
) -> Result<Vec<u8>> {
    tokio::task::spawn_blocking(move || {
        l2cap_exchange_blocking(mac, psm, &requests, max_response, timeout)
    })
    .await
    .map_err(|e| Error::Io(std::io::Error::other(e)))?
}

#[cfg(target_os = "linux")]
#[repr(C)]
struct SockAddrL2 {
    l2_family: libc::sa_family_t,
    l2_psm: u16,
    l2_bdaddr: [u8; 6],
    l2_cid: u16,
    l2_bdaddr_type: u8,
}

#[cfg(target_os = "linux")]
fn l2cap_exchange_blocking(
    mac: [u8; 6],
    psm: u16,
    requests: &[Vec<u8>],
    max_response: usize,
    timeout: Duration,
) -> Result<Vec<u8>> {
    const BTPROTO_L2CAP: libc::c_int = 0;

    // SAFETY: Standard POSIX socket creation for Linux AF_BLUETOOTH / L2CAP.
    let fd = unsafe { libc::socket(libc::AF_BLUETOOTH, libc::SOCK_SEQPACKET, BTPROTO_L2CAP) };
    if fd < 0 {
        return Err(Error::Io(std::io::Error::last_os_error()));
    }

    struct FdGuard(libc::c_int);
    impl Drop for FdGuard {
        fn drop(&mut self) {
            // SAFETY: `self.0` is an open file descriptor owned by this guard.
            unsafe {
                libc::close(self.0);
            }
        }
    }
    let _guard = FdGuard(fd);

    let tv = libc::timeval {
        tv_sec: timeout.as_secs() as libc::time_t,
        tv_usec: timeout.subsec_micros() as libc::suseconds_t,
    };
    // SAFETY: `tv` is a valid `timeval` for `SO_RCVTIMEO` and `SO_SNDTIMEO`.
    unsafe {
        libc::setsockopt(
            fd,
            libc::SOL_SOCKET,
            libc::SO_RCVTIMEO,
            (&raw const tv).cast(),
            std::mem::size_of::<libc::timeval>() as libc::socklen_t,
        );
        libc::setsockopt(
            fd,
            libc::SOL_SOCKET,
            libc::SO_SNDTIMEO,
            (&raw const tv).cast(),
            std::mem::size_of::<libc::timeval>() as libc::socklen_t,
        );
    }

    let mut bdaddr = mac;
    bdaddr.reverse();
    let addr = SockAddrL2 {
        l2_family: libc::AF_BLUETOOTH as libc::sa_family_t,
        l2_psm: psm.to_le(),
        l2_bdaddr: bdaddr,
        l2_cid: 0,
        l2_bdaddr_type: 0, // BDADDR_BREDR
    };

    // SAFETY: `addr` matches `struct sockaddr_l2` in `<bluetooth/l2cap.h>`.
    let rc = unsafe {
        libc::connect(
            fd,
            (&raw const addr).cast::<libc::sockaddr>(),
            std::mem::size_of::<SockAddrL2>() as libc::socklen_t,
        )
    };
    if rc < 0 {
        return Err(Error::Io(std::io::Error::last_os_error()));
    }

    for req in requests {
        if !req.is_empty() {
            // SAFETY: `req` is a valid byte slice.
            let written = unsafe { libc::write(fd, req.as_ptr().cast(), req.len()) };
            if written < 0 {
                return Err(Error::Io(std::io::Error::last_os_error()));
            }
        }
    }

    let mut buf = vec![0u8; max_response];
    // SAFETY: `buf` is a valid mutable byte buffer.
    let n = unsafe { libc::read(fd, buf.as_mut_ptr().cast(), buf.len()) };
    if n < 0 {
        return Err(Error::Io(std::io::Error::last_os_error()));
    }
    buf.truncate(n as usize);
    Ok(buf)
}

#[cfg(not(target_os = "linux"))]
fn l2cap_exchange_blocking(
    _mac: [u8; 6],
    _psm: u16,
    _requests: &[Vec<u8>],
    _max_response: usize,
    _timeout: Duration,
) -> Result<Vec<u8>> {
    Err(Error::Unsupported("L2CAP sockets are Linux-only"))
}
