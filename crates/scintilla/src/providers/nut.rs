// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Async Network UPS Tools (`upsd`, RFC 9271) TCP client provider.
//!
//! Queries configured NUT `upsd` servers (default `127.0.0.1:3493`) using the
//! standard plain-text protocol (`LIST UPS` and `LIST VAR <ups>`) to read
//! `battery.charge`, `battery.voltage`, and `ups.status`.

use std::collections::HashMap;
use std::time::{Duration, SystemTime};

use tokio::io::{AsyncBufReadExt, AsyncWriteExt, BufReader};
use tokio::net::TcpStream;

use crate::model::{
    BatteryCell, BatteryReport, CellRole, ChargingState, DeviceAddress, DeviceCategory, PowerState,
    RawObservation, ReadSource, Transport, UnavailableReason,
};

/// Default NUT `upsd` TCP port (RFC 9271).
pub const DEFAULT_PORT: u16 = 3493;

const IO_TIMEOUT: Duration = Duration::from_millis(500);

/// Discovers UPS devices exposed by the given `(host, port)` NUT servers.
pub(crate) async fn discover(servers: &[(String, u16)]) -> Vec<RawObservation> {
    let mut observations = Vec::new();
    for (host, port) in servers {
        if let Ok(mut found) = query_server(host, *port).await {
            observations.append(&mut found);
        }
    }
    observations
}

async fn query_server(host: &str, port: u16) -> std::io::Result<Vec<RawObservation>> {
    let stream = tokio::time::timeout(IO_TIMEOUT, TcpStream::connect((host, port)))
        .await
        .map_err(|_| std::io::Error::new(std::io::ErrorKind::TimedOut, "NUT connect timeout"))??;

    let (reader, mut writer) = stream.into_split();
    let mut lines = BufReader::new(reader).lines();

    writer.write_all(b"LIST UPS\n").await?;
    let ups_lines = read_block(&mut lines, "END LIST UPS").await?;
    let ups_list = parse_list_ups(&ups_lines);

    let mut observations = Vec::new();
    for (ups_name, description) in ups_list {
        let cmd = format!("LIST VAR {ups_name}\n");
        writer.write_all(cmd.as_bytes()).await?;
        let Ok(var_lines) = read_block(&mut lines, &format!("END LIST VAR {ups_name}")).await
        else {
            continue;
        };
        let vars = parse_list_var(&var_lines);
        observations.push(build_observation(host, port, &ups_name, description, &vars));
    }

    let _ = writer.write_all(b"LOGOUT\n").await;
    Ok(observations)
}

async fn read_block<R: AsyncBufReadExt + Unpin>(
    lines: &mut tokio::io::Lines<R>,
    end_marker: &str,
) -> std::io::Result<Vec<String>> {
    let mut out = Vec::new();
    loop {
        let next = tokio::time::timeout(IO_TIMEOUT, lines.next_line())
            .await
            .map_err(|_| std::io::Error::new(std::io::ErrorKind::TimedOut, "NUT read timeout"))??;
        let Some(line) = next else {
            break;
        };
        let trimmed = line.trim();
        if trimmed == end_marker || trimmed.starts_with("ERR ") {
            break;
        }
        out.push(trimmed.to_string());
    }
    Ok(out)
}

/// Parses `UPS <name> "<description>"` lines from a `LIST UPS` response.
#[must_use]
pub fn parse_list_ups(lines: &[String]) -> Vec<(String, Option<String>)> {
    let mut result = Vec::new();
    for line in lines {
        let Some(rest) = line.strip_prefix("UPS ") else {
            continue;
        };
        let mut parts = rest.splitn(2, ' ');
        let Some(name) = parts.next().filter(|s| !s.is_empty()) else {
            continue;
        };
        let desc = parts
            .next()
            .map(|d| unquote(d.trim()))
            .filter(|d| !d.is_empty() && d != "Unavailable");
        result.push((name.to_string(), desc));
    }
    result
}

/// Parses `VAR <ups> <key> "<value>"` lines from a `LIST VAR` response.
#[must_use]
pub fn parse_list_var(lines: &[String]) -> HashMap<String, String> {
    let mut vars = HashMap::new();
    for line in lines {
        let Some(rest) = line.strip_prefix("VAR ") else {
            continue;
        };
        let mut parts = rest.splitn(3, ' ');
        let _ups = parts.next();
        let Some(key) = parts.next() else { continue };
        let Some(val) = parts.next() else { continue };
        vars.insert(key.to_string(), unquote(val.trim()));
    }
    vars
}

fn unquote(s: &str) -> String {
    s.strip_prefix('"')
        .and_then(|inner| inner.strip_suffix('"'))
        .unwrap_or(s)
        .replace("\\\"", "\"")
}

/// Maps NUT `ups.status` tokens (`OL`, `OB`, `CHRG`, `DISCHRG`, `LB`) to [`ChargingState`].
#[must_use]
pub fn parse_ups_status(status: &str, pct: Option<f32>) -> ChargingState {
    let tokens: Vec<&str> = status.split_whitespace().collect();
    if tokens.contains(&"CHRG") {
        ChargingState::Charging
    } else if tokens.contains(&"DISCHRG") || tokens.contains(&"OB") {
        ChargingState::Discharging
    } else if tokens.contains(&"OL") {
        if pct.is_some_and(|p| p >= 99.5) {
            ChargingState::Full
        } else {
            ChargingState::NotCharging
        }
    } else {
        ChargingState::Unknown
    }
}

fn build_observation(
    host: &str,
    port: u16,
    ups_name: &str,
    description: Option<String>,
    vars: &HashMap<String, String>,
) -> RawObservation {
    let vendor = vars
        .get("device.mfr")
        .or_else(|| vars.get("ups.mfr"))
        .cloned()
        .filter(|s| !s.is_empty());
    let model = vars
        .get("device.model")
        .or_else(|| vars.get("ups.model"))
        .cloned()
        .filter(|s| !s.is_empty());

    let display_name = match (&vendor, &model) {
        (Some(v), Some(m)) if !m.starts_with(v.as_str()) => Some(format!("{v} {m}")),
        (_, Some(m)) => Some(m.clone()),
        _ => description.or_else(|| Some(ups_name.to_string())),
    };

    let pct = vars
        .get("battery.charge")
        .and_then(|s| s.parse::<f32>().ok())
        .filter(|p| (0.0..=100.0).contains(p));
    let voltage_mv = vars
        .get("battery.voltage")
        .and_then(|s| s.parse::<f32>().ok())
        .filter(|&v| v > 0.0)
        .map(|v| (v * 1000.0).round() as u32);
    let charging = vars
        .get("ups.status")
        .map(|s| parse_ups_status(s, pct))
        .unwrap_or(ChargingState::Unknown);

    let power = if let Some(percentage) = pct {
        PowerState::Available(BatteryReport {
            cells: vec![BatteryCell {
                role: CellRole::Primary,
                percentage: Some(percentage),
                coarse: None,
                charging,
                voltage_mv,
            }],
            source: ReadSource::Nut,
            updated_at: SystemTime::now(),
        })
    } else {
        PowerState::Unavailable {
            reason: UnavailableReason::UnsupportedProtocol,
        }
    };

    RawObservation {
        addresses: vec![DeviceAddress::NutUps {
            host: host.to_string(),
            port,
            name: ups_name.to_string(),
        }],
        name: display_name,
        vendor,
        model,
        vendor_id: None,
        product_id: None,
        category: DeviceCategory::Ups,
        transport: Transport::Network,
        power,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_nut_ups_and_vars() {
        let ups_lines = vec![
            "BEGIN LIST UPS".to_string(),
            "UPS cyberpower \"Desk UPS\"".to_string(),
        ];
        let ups = parse_list_ups(&ups_lines);
        assert_eq!(ups, vec![("cyberpower".into(), Some("Desk UPS".into()))]);

        let var_lines = vec![
            "VAR cyberpower battery.charge \"95\"".to_string(),
            "VAR cyberpower battery.voltage \"13.6\"".to_string(),
            "VAR cyberpower ups.status \"OL CHRG\"".to_string(),
            "VAR cyberpower device.mfr \"CyberPower\"".to_string(),
            "VAR cyberpower device.model \"CP1500PFCLCD\"".to_string(),
        ];
        let vars = parse_list_var(&var_lines);
        let obs = build_observation("127.0.0.1", DEFAULT_PORT, "cyberpower", None, &vars);
        assert_eq!(obs.name.as_deref(), Some("CyberPower CP1500PFCLCD"));
        assert_eq!(obs.category, DeviceCategory::Ups);
        let report = obs.power.report().unwrap();
        assert_eq!(report.primary_percentage(), Some(95.0));
        assert_eq!(report.cells[0].charging, ChargingState::Charging);
        assert_eq!(report.cells[0].voltage_mv, Some(13600));
        assert_eq!(report.source, ReadSource::Nut);
    }
}
