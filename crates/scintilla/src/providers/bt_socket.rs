// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Blocking Linux `AF_BLUETOOTH` client sockets (RFCOMM and L2CAP) with deadline-based reads,
//! plus a minimal SDP client that resolves a service UUID to its RFCOMM channel.
//!
//! Vendor protocols rarely answer with exactly one packet: most send an ACK, a handshake
//! reply or unsolicited status first. Drivers therefore get a [`BtSocket`] inside a blocking
//! closure ([`with_rfcomm`] / [`with_l2cap`]) and read until they see the frame they want or
//! the deadline passes.

use std::time::{Duration, Instant};

use crate::error::{Error, Result};

/// A connected Bluetooth socket. RFCOMM sockets are byte streams; L2CAP (`SOCK_SEQPACKET`)
/// sockets return one packet per [`BtSocket::recv`].
pub struct BtSocket {
    #[cfg(target_os = "linux")]
    fd: std::os::fd::OwnedFd,
}

/// Parses a 128-bit UUID string (`96cc203e-5068-46ad-b32d-e316f5e069ba`) into big-endian bytes.
#[must_use]
pub fn parse_uuid128(uuid: &str) -> Option<[u8; 16]> {
    let hex: String = uuid.chars().filter(|c| *c != '-').collect();
    if hex.len() != 32 {
        return None;
    }
    let mut out = [0u8; 16];
    for (i, byte) in out.iter_mut().enumerate() {
        *byte = u8::from_str_radix(hex.get(i * 2..i * 2 + 2)?, 16).ok()?;
    }
    Some(out)
}

/// Runs `f` on a blocking thread with a socket connected to RFCOMM `channel` on `mac`.
pub async fn with_rfcomm<T, F>(
    mac: [u8; 6],
    channel: u8,
    connect_timeout: Duration,
    f: F,
) -> Result<T>
where
    F: FnOnce(&mut BtSocket) -> Result<T> + Send + 'static,
    T: Send + 'static,
{
    run_blocking(move || {
        let mut sock = BtSocket::connect_rfcomm(mac, channel, connect_timeout)?;
        f(&mut sock)
    })
    .await
}

/// Runs `f` on a blocking thread with a socket connected to L2CAP `psm` on `mac` (BR/EDR).
pub async fn with_l2cap<T, F>(mac: [u8; 6], psm: u16, connect_timeout: Duration, f: F) -> Result<T>
where
    F: FnOnce(&mut BtSocket) -> Result<T> + Send + 'static,
    T: Send + 'static,
{
    run_blocking(move || {
        let mut sock = BtSocket::connect_l2cap(mac, psm, connect_timeout)?;
        f(&mut sock)
    })
    .await
}

async fn run_blocking<T, F>(f: F) -> Result<T>
where
    F: FnOnce() -> Result<T> + Send + 'static,
    T: Send + 'static,
{
    tokio::task::spawn_blocking(f)
        .await
        .map_err(|e| Error::Io(std::io::Error::other(e)))?
}

impl BtSocket {
    /// Reads from a byte stream into `buf` until `parse` returns `Some`, or `deadline` passes.
    /// `parse` sees everything received so far and may drain consumed bytes from it.
    pub fn read_until<T>(
        &mut self,
        deadline: Instant,
        buf: &mut Vec<u8>,
        mut parse: impl FnMut(&mut Vec<u8>) -> Option<T>,
    ) -> Result<T> {
        if let Some(v) = parse(buf) {
            return Ok(v);
        }
        let mut chunk = [0u8; 1024];
        loop {
            let Some(n) = self.recv(&mut chunk, deadline)? else {
                return Err(Error::Timeout("bluetooth socket".into()));
            };
            if n == 0 {
                return Err(Error::Io(std::io::Error::from(
                    std::io::ErrorKind::UnexpectedEof,
                )));
            }
            buf.extend_from_slice(&chunk[..n]);
            if let Some(v) = parse(buf) {
                return Ok(v);
            }
        }
    }

    /// Receives packets until `parse` accepts one, or `deadline` passes.
    pub fn recv_packet_until<T>(
        &mut self,
        deadline: Instant,
        mut parse: impl FnMut(&[u8]) -> Option<T>,
    ) -> Result<T> {
        let mut pkt = [0u8; 1024];
        loop {
            let Some(n) = self.recv(&mut pkt, deadline)? else {
                return Err(Error::Timeout("bluetooth socket".into()));
            };
            if n == 0 {
                return Err(Error::Io(std::io::Error::from(
                    std::io::ErrorKind::UnexpectedEof,
                )));
            }
            if let Some(v) = parse(&pkt[..n]) {
                return Ok(v);
            }
        }
    }
}

#[cfg(target_os = "linux")]
mod sys {
    use std::os::fd::{AsRawFd, FromRawFd, OwnedFd};
    use std::time::{Duration, Instant};

    use super::BtSocket;
    use crate::error::{Error, Result};

    const BTPROTO_L2CAP: libc::c_int = 0;
    const BTPROTO_RFCOMM: libc::c_int = 3;

    #[repr(C)]
    struct SockAddrRc {
        rc_family: libc::sa_family_t,
        rc_bdaddr: [u8; 6],
        rc_channel: u8,
    }

    #[repr(C)]
    struct SockAddrL2 {
        l2_family: libc::sa_family_t,
        l2_psm: u16,
        l2_bdaddr: [u8; 6],
        l2_cid: u16,
        l2_bdaddr_type: u8,
    }

    fn last_err() -> Error {
        Error::Io(std::io::Error::last_os_error())
    }

    fn socket(ty: libc::c_int, proto: libc::c_int, timeout: Duration) -> Result<OwnedFd> {
        // SAFETY: Standard POSIX socket creation for Linux AF_BLUETOOTH.
        let raw = unsafe { libc::socket(libc::AF_BLUETOOTH, ty | libc::SOCK_CLOEXEC, proto) };
        if raw < 0 {
            return Err(last_err());
        }
        // SAFETY: `raw` is a freshly created, owned file descriptor.
        let fd = unsafe { OwnedFd::from_raw_fd(raw) };
        // Bluetooth sockets honor SO_SNDTIMEO for connect().
        let tv = libc::timeval {
            tv_sec: timeout.as_secs() as libc::time_t,
            tv_usec: timeout.subsec_micros() as libc::suseconds_t,
        };
        // SAFETY: `tv` is a valid `timeval` for `SO_SNDTIMEO`.
        unsafe {
            libc::setsockopt(
                fd.as_raw_fd(),
                libc::SOL_SOCKET,
                libc::SO_SNDTIMEO,
                (&raw const tv).cast(),
                std::mem::size_of::<libc::timeval>() as libc::socklen_t,
            );
        }
        Ok(fd)
    }

    fn connect<A>(fd: &OwnedFd, addr: &A) -> Result<()> {
        // SAFETY: `addr` is a `#[repr(C)]` Bluetooth sockaddr matching the kernel layout.
        let rc = unsafe {
            libc::connect(
                fd.as_raw_fd(),
                std::ptr::from_ref(addr).cast::<libc::sockaddr>(),
                std::mem::size_of::<A>() as libc::socklen_t,
            )
        };
        if rc < 0 {
            let err = std::io::Error::last_os_error();
            return Err(
                if matches!(err.raw_os_error(), Some(libc::EAGAIN | libc::EINPROGRESS)) {
                    Error::Timeout("bluetooth connect".into())
                } else {
                    Error::Io(err)
                },
            );
        }
        Ok(())
    }

    fn reversed(mac: [u8; 6]) -> [u8; 6] {
        // BlueZ expects bdaddr bytes in reverse (little-endian) order.
        let mut b = mac;
        b.reverse();
        b
    }

    impl BtSocket {
        pub(super) fn connect_rfcomm(mac: [u8; 6], channel: u8, timeout: Duration) -> Result<Self> {
            let fd = socket(libc::SOCK_STREAM, BTPROTO_RFCOMM, timeout)?;
            let addr = SockAddrRc {
                rc_family: libc::AF_BLUETOOTH as libc::sa_family_t,
                rc_bdaddr: reversed(mac),
                rc_channel: channel,
            };
            connect(&fd, &addr)?;
            Ok(Self { fd })
        }

        pub(super) fn connect_l2cap(mac: [u8; 6], psm: u16, timeout: Duration) -> Result<Self> {
            let fd = socket(libc::SOCK_SEQPACKET, BTPROTO_L2CAP, timeout)?;
            let addr = SockAddrL2 {
                l2_family: libc::AF_BLUETOOTH as libc::sa_family_t,
                l2_psm: psm.to_le(),
                l2_bdaddr: reversed(mac),
                l2_cid: 0,
                l2_bdaddr_type: 0, // BDADDR_BREDR
            };
            connect(&fd, &addr)?;
            Ok(Self { fd })
        }

        /// Sends all of `data`.
        pub fn send(&mut self, data: &[u8]) -> Result<()> {
            let mut off = 0;
            while off < data.len() {
                // SAFETY: `data[off..]` is a valid byte slice.
                let n = unsafe {
                    libc::send(
                        self.fd.as_raw_fd(),
                        data[off..].as_ptr().cast(),
                        data.len() - off,
                        libc::MSG_NOSIGNAL,
                    )
                };
                if n < 0 {
                    return Err(last_err());
                }
                off += n as usize;
            }
            Ok(())
        }

        /// Receives into `buf`; `Ok(None)` when `deadline` passed first.
        pub fn recv(&mut self, buf: &mut [u8], deadline: Instant) -> Result<Option<usize>> {
            let remaining = deadline.saturating_duration_since(Instant::now());
            let mut pfd = libc::pollfd {
                fd: self.fd.as_raw_fd(),
                events: libc::POLLIN,
                revents: 0,
            };
            let ms = remaining.as_millis().min(i32::MAX as u128) as libc::c_int;
            // SAFETY: `pfd` points to a valid stack `pollfd`.
            let ready = unsafe { libc::poll(&mut pfd, 1, ms) };
            if ready < 0 {
                return Err(last_err());
            }
            if ready == 0 {
                return Ok(None);
            }
            // SAFETY: `buf` is a valid mutable byte buffer.
            let n =
                unsafe { libc::recv(self.fd.as_raw_fd(), buf.as_mut_ptr().cast(), buf.len(), 0) };
            if n < 0 {
                return Err(last_err());
            }
            Ok(Some(n as usize))
        }
    }
}

#[cfg(not(target_os = "linux"))]
mod sys {
    use std::time::{Duration, Instant};

    use super::BtSocket;
    use crate::error::{Error, Result};

    impl BtSocket {
        pub(super) fn connect_rfcomm(_: [u8; 6], _: u8, _: Duration) -> Result<Self> {
            Err(Error::Unsupported("Bluetooth sockets are Linux-only"))
        }
        pub(super) fn connect_l2cap(_: [u8; 6], _: u16, _: Duration) -> Result<Self> {
            Err(Error::Unsupported("Bluetooth sockets are Linux-only"))
        }
        /// Sends all of `data`.
        pub fn send(&mut self, _: &[u8]) -> Result<()> {
            Err(Error::Unsupported("Bluetooth sockets are Linux-only"))
        }
        /// Receives into `buf`; `Ok(None)` when `deadline` passed first.
        pub fn recv(&mut self, _: &mut [u8], _: Instant) -> Result<Option<usize>> {
            Err(Error::Unsupported("Bluetooth sockets are Linux-only"))
        }
    }
}

// ---------------------------------------------------------------------------------------------
// SDP
// ---------------------------------------------------------------------------------------------

const SDP_PSM: u16 = 0x0001;
const ATTR_PROTOCOL_DESCRIPTOR_LIST: u16 = 0x0004;
const UUID_RFCOMM: u16 = 0x0003;

/// Resolves the RFCOMM channel of the service with 128-bit `uuid` on `mac` via SDP.
/// Returns `Ok(None)` when the device has no such service.
pub async fn rfcomm_channel_for(mac: [u8; 6], uuid: &str, timeout: Duration) -> Result<Option<u8>> {
    let Some(uuid) = parse_uuid128(uuid) else {
        return Err(Error::Protocol {
            source_name: "sdp",
            detail: "invalid service UUID".into(),
        });
    };
    with_l2cap(mac, SDP_PSM, timeout, move |sock| {
        let deadline = Instant::now() + timeout;
        let mut lists = Vec::new();
        let mut continuation: Vec<u8> = Vec::new();
        for tid in 1u16..=16 {
            sock.send(&build_search_attribute_request(tid, &uuid, &continuation))?;
            let (chunk, cont) =
                sock.recv_packet_until(deadline, |pkt| parse_search_attribute_response(pkt, tid))?;
            lists.extend_from_slice(&chunk);
            if cont.is_empty() {
                return Ok(rfcomm_channel_from_attribute_lists(&lists));
            }
            continuation = cont;
        }
        Err(Error::Protocol {
            source_name: "sdp",
            detail: "too many continuation responses".into(),
        })
    })
    .await
}

/// Builds an `SDP_ServiceSearchAttributeRequest` for `uuid`, asking only for the
/// ProtocolDescriptorList attribute.
#[must_use]
pub fn build_search_attribute_request(tid: u16, uuid: &[u8; 16], continuation: &[u8]) -> Vec<u8> {
    let mut params = vec![0x35, 0x11, 0x1C];
    params.extend_from_slice(uuid);
    params.extend_from_slice(&0xFFFFu16.to_be_bytes()); // MaximumAttributeByteCount
    params.extend_from_slice(&[0x35, 0x03, 0x09]);
    params.extend_from_slice(&ATTR_PROTOCOL_DESCRIPTOR_LIST.to_be_bytes());
    params.push(u8::try_from(continuation.len()).unwrap_or(0));
    params.extend_from_slice(continuation);

    let mut pdu = vec![0x06];
    pdu.extend_from_slice(&tid.to_be_bytes());
    pdu.extend_from_slice(&u16::try_from(params.len()).unwrap_or(0).to_be_bytes());
    pdu.extend_from_slice(&params);
    pdu
}

/// Parses an `SDP_ServiceSearchAttributeResponse` into (attribute list bytes, continuation).
#[must_use]
pub fn parse_search_attribute_response(pkt: &[u8], tid: u16) -> Option<(Vec<u8>, Vec<u8>)> {
    if pkt.len() < 7 || pkt[0] != 0x07 || u16::from_be_bytes([pkt[1], pkt[2]]) != tid {
        return None;
    }
    let count = usize::from(u16::from_be_bytes([pkt[5], pkt[6]]));
    let lists = pkt.get(7..7 + count)?;
    let cont_len = usize::from(*pkt.get(7 + count)?);
    let cont = pkt.get(8 + count..8 + count + cont_len)?;
    Some((lists.to_vec(), cont.to_vec()))
}

#[derive(Debug)]
enum Elem {
    Uint(u64),
    Uuid(Vec<u8>),
    Seq(Vec<Elem>),
    Other,
}

fn parse_elem(data: &[u8]) -> Option<(Elem, usize)> {
    let hdr = *data.first()?;
    let ty = hdr >> 3;
    let size_idx = hdr & 0x07;
    let (len, hdr_len) = match size_idx {
        0 if ty == 0 => (0, 1),
        0 => (1, 1),
        1 => (2, 1),
        2 => (4, 1),
        3 => (8, 1),
        4 => (16, 1),
        5 => (usize::from(*data.get(1)?), 2),
        6 => (
            usize::from(u16::from_be_bytes([*data.get(1)?, *data.get(2)?])),
            3,
        ),
        _ => (
            usize::try_from(u32::from_be_bytes([
                *data.get(1)?,
                *data.get(2)?,
                *data.get(3)?,
                *data.get(4)?,
            ]))
            .ok()?,
            5,
        ),
    };
    let body = data.get(hdr_len..hdr_len + len)?;
    let elem = match ty {
        1 => Elem::Uint(
            body.iter()
                .take(8)
                .fold(0u64, |acc, &b| (acc << 8) | u64::from(b)),
        ),
        3 => Elem::Uuid(body.to_vec()),
        6 | 7 => {
            let mut items = Vec::new();
            let mut off = 0;
            while off < body.len() {
                let (item, used) = parse_elem(&body[off..])?;
                items.push(item);
                off += used;
            }
            Elem::Seq(items)
        }
        _ => Elem::Other,
    };
    Some((elem, hdr_len + len))
}

fn is_uuid16(uuid: &[u8], short: u16) -> bool {
    const BASE_TAIL: [u8; 12] = [
        0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB,
    ];
    match uuid.len() {
        2 => u16::from_be_bytes([uuid[0], uuid[1]]) == short,
        4 => u32::from_be_bytes([uuid[0], uuid[1], uuid[2], uuid[3]]) == u32::from(short),
        16 => {
            uuid[..2] == [0, 0]
                && u16::from_be_bytes([uuid[2], uuid[3]]) == short
                && uuid[4..] == BASE_TAIL
        }
        _ => false,
    }
}

/// Finds the first RFCOMM channel in a sequence of SDP attribute lists.
#[must_use]
pub fn rfcomm_channel_from_attribute_lists(lists: &[u8]) -> Option<u8> {
    let (root, _) = parse_elem(lists)?;
    let Elem::Seq(records) = root else {
        return None;
    };
    for record in records {
        let Elem::Seq(attrs) = record else { continue };
        for pair in attrs.chunks(2) {
            let [Elem::Uint(id), Elem::Seq(protocols)] = pair else {
                continue;
            };
            if *id != u64::from(ATTR_PROTOCOL_DESCRIPTOR_LIST) {
                continue;
            }
            for proto in protocols {
                if let Elem::Seq(items) = proto
                    && let [Elem::Uuid(uuid), Elem::Uint(channel), ..] = items.as_slice()
                    && is_uuid16(uuid, UUID_RFCOMM)
                {
                    return u8::try_from(*channel).ok();
                }
            }
        }
    }
    None
}

/// RFCOMM channels to try, in order: the one SDP reports for each of `uuids`, then `fallback`.
pub async fn candidate_channels(mac: [u8; 6], uuids: &[&str], fallback: &[u8]) -> Vec<u8> {
    let mut channels = Vec::new();
    for uuid in uuids {
        if let Ok(Some(ch)) = rfcomm_channel_for(mac, uuid, Duration::from_millis(1500)).await
            && !channels.contains(&ch)
        {
            channels.push(ch);
        }
    }
    // Only fall back to guessing when SDP itself was unreachable or found nothing.
    if channels.is_empty() {
        channels.extend_from_slice(fallback);
    }
    channels
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_uuid() {
        let u = parse_uuid128("96cc203e-5068-46ad-b32d-e316f5e069ba").unwrap();
        assert_eq!(u[0], 0x96);
        assert_eq!(u[15], 0xBA);
        assert!(parse_uuid128("1234").is_none());
    }

    #[test]
    fn builds_request_and_finds_rfcomm_channel() {
        let uuid = parse_uuid128("96cc203e-5068-46ad-b32d-e316f5e069ba").unwrap();
        let req = build_search_attribute_request(1, &uuid, &[]);
        assert_eq!(&req[..3], &[0x06, 0x00, 0x01]);
        assert_eq!(
            usize::from(u16::from_be_bytes([req[3], req[4]])),
            req.len() - 5
        );

        // DES{ DES{ uint16 0x0004, DES{ DES{UUID16 0x0100}, DES{UUID16 0x0003, uint8 9} } } }
        let lists = [
            0x35, 0x13, 0x35, 0x11, 0x09, 0x00, 0x04, 0x35, 0x0C, 0x35, 0x03, 0x19, 0x01, 0x00,
            0x35, 0x05, 0x19, 0x00, 0x03, 0x08, 0x09,
        ];
        let mut pkt = vec![0x07, 0x00, 0x01, 0x00, 0x00, 0x00, lists.len() as u8];
        pkt.extend_from_slice(&lists);
        pkt.push(0);
        let (got, cont) = parse_search_attribute_response(&pkt, 1).unwrap();
        assert!(cont.is_empty());
        assert_eq!(rfcomm_channel_from_attribute_lists(&got), Some(9));
    }
}
