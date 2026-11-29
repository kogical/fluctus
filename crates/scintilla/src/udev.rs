// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0 OR MIT

//! Structured Linux `udev` setup guidance and optional Polkit-backed rule installation.
//!
//! When `scintilla` encounters [`crate::UnavailableReason::PermissionDenied`] (or
//! [`crate::Error::PermissionDenied`]) on a `/dev/hidraw*` device, consuming apps can
//! call [`crate::Device::udev_setup`] or [`crate::Error::udev_setup`] to get a
//! [`UdevSetup`] ready to wire directly into a UI:
//!
//! - [`UdevSetup::summary`] — short headline for a banner or inline notice
//! - [`UdevSetup::guide_text`] — friendly explanation ("you only need to do this once")
//! - [`UdevSetup::rules`] — exact udev rule text for a **Copy rules** button
//! - [`UdevSetup::learn_more_text`] — full step-by-step manual setup instructions
//! - [`UdevSetup::can_apply`] + [`try_apply`] — one-click **Apply…** button on Linux
//!   desktops with Polkit (`pkexec`), returning a structured [`UdevApplyOutcome`]

use std::path::Path;

#[cfg(feature = "serde")]
use serde::{Deserialize, Serialize};

/// Filename of the udev rules packages ship (`/usr/lib/udev/rules.d/70-scintilla.rules`).
pub const UDEV_RULES_FILENAME: &str = "70-scintilla.rules";

/// Where [`try_apply`] and the copyable install command put rules a user adds.
///
/// It deliberately differs from [`UDEV_RULES_FILENAME`]: a file in `/etc` with the same name as
/// one in `/usr/lib` replaces it entirely, so installing one vendor's rule there would silently
/// revoke every other vendor from the packaged file.
pub const UDEV_RULES_PATH: &str = "/etc/udev/rules.d/71-scintilla-local.rules";

/// Complete udev ruleset shipped with `scintilla` covering every supported HID vendor.
pub const ALL_UDEV_RULES: &str = include_str!("../udev/70-scintilla.rules");

/// Outcome of calling [`try_apply`] or [`try_apply_all`] behind a UI button press.
#[derive(Debug, Clone, PartialEq, Eq)]
#[cfg_attr(feature = "serde", derive(Serialize, Deserialize))]
pub enum UdevApplyOutcome {
    /// Rules were merged into [`UDEV_RULES_PATH`] and `udev` was reloaded.
    Applied,
    /// The user dismissed or cancelled the administrator authentication modal.
    Cancelled,
    /// Automatic elevation is unavailable on this platform; fall back to manual setup.
    Unsupported { reason: String },
    /// Rule installation failed with an error.
    Failed { message: String },
}

impl UdevApplyOutcome {
    /// Returns `true` if the rules were successfully installed and reloaded.
    #[must_use]
    pub const fn is_applied(&self) -> bool {
        matches!(self, Self::Applied)
    }
}

/// UI-ready guidance for resolving a missing Linux `udev` `uaccess` rule.
#[derive(Debug, Clone, PartialEq, Eq)]
#[cfg_attr(feature = "serde", derive(Serialize, Deserialize))]
pub struct UdevSetup {
    summary: String,
    guide_text: String,
    rules_path: String,
    rules: String,
    install_command: String,
    learn_more_text: String,
    can_apply: bool,
}

impl UdevSetup {
    /// Builds a [`UdevSetup`] tailored to a specific device that returned `PermissionDenied`.
    #[must_use]
    pub fn for_device(
        device_name: &str,
        vendor_id: Option<u16>,
        hidraw_path: Option<&Path>,
    ) -> Self {
        let clean_name = device_name.trim();
        let subject = if clean_name.is_empty() {
            "this device".to_string()
        } else {
            clean_name.to_string()
        };

        let rules = match vendor_id {
            Some(vid) => rule_for_vendor(vid, (!clean_name.is_empty()).then_some(clean_name)),
            None => ALL_UDEV_RULES.to_string(),
        };

        let summary = format!(
            "Permission needed to read battery for {subject} — install the udev rule once to grant access."
        );

        let path_note = hidraw_path
            .map(|p| format!(" ({})", p.display()))
            .unwrap_or_default();

        let guide_text = format!(
            "Linux restricts direct access to raw HID devices{path_note} by default. \
             Installing this udev rule lets your active desktop session talk to the device's \
             vendor interface (never its keyboard interface), so the battery can be read \
             without root privileges. You only need to do this once."
        );

        let install_command = install_command(&rules);

        let learn_more_text = format!(
            "Why this is needed\n\
             Linux protects /dev/hidraw* nodes so arbitrary apps cannot talk to USB receivers. \
             A udev `uaccess` rule grants only your active desktop session access to the \
             device's vendor interface — you only need to set this up once.\n\n\
             Manual setup\n\
             1. Add the rules below to {UDEV_RULES_PATH} (keep any lines already there):\n\n\
             {rules}\n\
             2. Reload udev rules and re-trigger hidraw devices:\n\n\
             sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=hidraw\n\n\
             3. If the battery level does not appear right away, unplug and replug the receiver."
        );

        Self {
            summary,
            guide_text,
            rules_path: UDEV_RULES_PATH.to_string(),
            rules,
            install_command,
            learn_more_text,
            can_apply: can_apply(),
        }
    }

    /// Builds a generic [`UdevSetup`] containing the full bundled ruleset for all supported vendors.
    #[must_use]
    pub fn all() -> Self {
        Self::for_device("", None, None)
    }

    /// Short headline suitable for a banner or inline notice.
    #[must_use]
    pub fn summary(&self) -> &str {
        &self.summary
    }

    /// Friendly explanation reassuring the user that this is a one-time setup.
    #[must_use]
    pub fn guide_text(&self) -> &str {
        &self.guide_text
    }

    /// Target path on disk (`/etc/udev/rules.d/70-scintilla.rules`).
    #[must_use]
    pub fn rules_path(&self) -> &str {
        &self.rules_path
    }

    /// Exact udev rule text ready for a **Copy rules** button or [`try_apply`].
    #[must_use]
    pub fn rules(&self) -> &str {
        &self.rules
    }

    /// Copyable shell command for manual terminal installation.
    #[must_use]
    pub fn install_command(&self) -> &str {
        &self.install_command
    }

    /// Full step-by-step setup guide for a **Learn more** dialog or help drawer.
    #[must_use]
    pub fn learn_more_text(&self) -> &str {
        &self.learn_more_text
    }

    /// `true` when [`try_apply`] can show a native Polkit administrator prompt (`pkexec`).
    #[must_use]
    pub const fn can_apply(&self) -> bool {
        self.can_apply
    }
}

/// Builds a single minimal udev rule for `vendor_id` (formatted as 4 lowercase hex digits).
#[must_use]
pub fn rule_for_vendor(vendor_id: u16, label: Option<&str>) -> String {
    let comment = match label.filter(|s| !s.trim().is_empty()) {
        Some(name) => format!("# {name} (0x{vendor_id:04x})\n"),
        None => format!("# USB vendor 0x{vendor_id:04x}\n"),
    };
    format!(
        "{comment}SUBSYSTEM==\"hidraw\", ATTRS{{idVendor}}==\"{vendor_id:04x}\", ENV{{SCINTILLA_HID}}=\"1\"\n{GRANT_RULE}"
    )
}

/// Grants access to hidraw nodes marked `SCINTILLA_HID=1`, except boot-keyboard interfaces.
/// It is a separate rule because udev needs every `ATTRS` key of one rule to match the same
/// parent device, and `idVendor` / `bInterfaceProtocol` live on different ones.
pub const GRANT_RULE: &str = "SUBSYSTEM==\"hidraw\", ENV{SCINTILLA_HID}==\"1\", ATTRS{bInterfaceProtocol}==\"00|02\", TAG+=\"uaccess\"\n";

/// The rule lines of `rules` (comments and blank lines dropped).
fn rule_lines(rules: &str) -> impl Iterator<Item = &str> {
    rules
        .lines()
        .map(str::trim)
        .filter(|l| !l.is_empty() && !l.starts_with('#'))
}

/// Shell snippet (run as root with the rule lines on stdin) that appends every line not
/// already present in [`UDEV_RULES_PATH`] and reloads udev.
fn merge_script() -> String {
    format!(
        "f={UDEV_RULES_PATH}; mkdir -p /etc/udev/rules.d && touch \"$f\" && \
         while IFS= read -r l; do grep -qxF -- \"$l\" \"$f\" || printf '%s\\n' \"$l\" >> \"$f\"; done && \
         chmod 0644 \"$f\" && udevadm control --reload-rules && \
         udevadm trigger --subsystem-match=hidraw && udevadm trigger --subsystem-match=tty"
    )
}

/// A one-line command (bash, zsh and fish) that merges the rule lines of `rules` into
/// [`UDEV_RULES_PATH`] without dropping lines added earlier, then reloads udev.
#[must_use]
pub fn install_command(rules: &str) -> String {
    let quoted: Vec<String> = rule_lines(rules)
        .map(|l| format!("'{}'", l.replace('\'', r"'\''")))
        .collect();
    let script = merge_script().replace('\'', r"'\''");
    format!(
        "printf '%s\\n' {} | sudo sh -c '{script}'",
        quoted.join(" ")
    )
}

/// Returns `true` if this platform supports one-click rule installation via Polkit (`pkexec`).
#[must_use]
pub fn can_apply() -> bool {
    #[cfg(target_os = "linux")]
    {
        std::env::var_os("PATH").is_some_and(|paths| {
            std::env::split_paths(&paths).any(|dir| dir.join("pkexec").is_file())
        })
    }
    #[cfg(not(target_os = "linux"))]
    {
        false
    }
}

/// Installs `rules_content` to [`UDEV_RULES_PATH`] and reloads `udev` via `pkexec`,
/// showing the desktop's native Polkit administrator authentication modal.
///
/// Intended to be called directly behind an **Apply…** button when [`can_apply`] is `true`.
pub async fn try_apply(rules_content: &str) -> UdevApplyOutcome {
    #[cfg(target_os = "linux")]
    {
        use std::process::Stdio;
        use tokio::io::AsyncWriteExt;
        use tokio::process::Command;

        if !can_apply() {
            return UdevApplyOutcome::Unsupported {
                reason: "pkexec is not available on this system; install the udev rules manually."
                    .to_string(),
            };
        }

        // Merge instead of overwrite: rules applied earlier for other vendors must survive.
        let script = merge_script();
        let merged: String = rule_lines(rules_content)
            .map(|l| format!("{l}\n"))
            .collect();
        let rules_content = merged.as_str();

        let mut child = match Command::new("pkexec")
            .args(["sh", "-c", &script])
            .stdin(Stdio::piped())
            .stdout(Stdio::null())
            .stderr(Stdio::piped())
            .spawn()
        {
            Ok(c) => c,
            Err(err) => {
                return UdevApplyOutcome::Failed {
                    message: format!("failed to launch pkexec: {err}"),
                };
            }
        };

        if let Some(mut stdin) = child.stdin.take() {
            if let Err(err) = stdin.write_all(rules_content.as_bytes()).await {
                return UdevApplyOutcome::Failed {
                    message: format!("failed to pass udev rules to pkexec: {err}"),
                };
            }
            let _ = stdin.shutdown().await;
        }

        let output = match child.wait_with_output().await {
            Ok(o) => o,
            Err(err) => {
                return UdevApplyOutcome::Failed {
                    message: format!("failed waiting for pkexec: {err}"),
                };
            }
        };

        if output.status.success() {
            return UdevApplyOutcome::Applied;
        }

        // pkexec exits with 126 when the user dismisses the Polkit dialog and 127 when
        // authorization was refused.
        if matches!(output.status.code(), Some(126 | 127)) {
            return UdevApplyOutcome::Cancelled;
        }

        let stderr = String::from_utf8_lossy(&output.stderr).trim().to_string();
        let message = if stderr.is_empty() {
            format!("pkexec exited with status {}", output.status)
        } else {
            stderr
        };
        UdevApplyOutcome::Failed { message }
    }
    #[cfg(not(target_os = "linux"))]
    {
        let _ = rules_content;
        UdevApplyOutcome::Unsupported {
            reason: "udev rules are only applicable on Linux.".to_string(),
        }
    }
}

/// Convenience wrapper around [`try_apply`] that installs [`ALL_UDEV_RULES`] for every vendor.
pub async fn try_apply_all() -> UdevApplyOutcome {
    try_apply(ALL_UDEV_RULES).await
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn generates_vendor_specific_udev_setup() {
        let setup =
            UdevSetup::for_device("Keychron M6", Some(0x3434), Some(Path::new("/dev/hidraw3")));
        assert!(setup.summary().contains("Keychron M6"));
        assert!(setup.guide_text().contains("once"));
        assert!(setup.guide_text().contains("/dev/hidraw3"));
        assert!(setup.rules().contains("ATTRS{idVendor}==\"3434\""));
        assert!(setup.rules().contains("TAG+=\"uaccess\""));
        assert!(
            setup.rules().contains("bInterfaceProtocol"),
            "keyboard interfaces stay locked"
        );
        assert!(
            setup
                .install_command()
                .contains("udevadm control --reload-rules")
        );
        assert!(setup.install_command().contains(UDEV_RULES_PATH));
        assert!(!setup.guide_text().contains("read-only"));
        assert!(setup.learn_more_text().contains(UDEV_RULES_PATH));
    }

    #[cfg(target_os = "linux")]
    #[test]
    fn applying_twice_merges_vendors_without_duplicates() {
        use std::io::Write;
        let dir = std::env::temp_dir().join(format!("scintilla-udev-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let file = dir.join("71-test.rules");
        // The real script with the target path swapped and the root-only steps removed.
        let script = merge_script()
            .replace(UDEV_RULES_PATH, file.to_str().unwrap())
            .split(" && udevadm")
            .next()
            .unwrap()
            .replace("mkdir -p /etc/udev/rules.d && ", "");
        for vid in [0x3434, 0x046d, 0x3434] {
            let mut child = std::process::Command::new("sh")
                .args(["-c", &script])
                .stdin(std::process::Stdio::piped())
                .spawn()
                .unwrap();
            let lines: String = rule_lines(&rule_for_vendor(vid, None))
                .map(|l| format!("{l}\n"))
                .collect();
            child
                .stdin
                .take()
                .unwrap()
                .write_all(lines.as_bytes())
                .unwrap();
            assert!(child.wait().unwrap().success());
        }
        let merged = std::fs::read_to_string(&file).unwrap();
        let _ = std::fs::remove_dir_all(&dir);
        assert!(merged.contains("\"3434\""));
        assert!(merged.contains("\"046d\""));
        assert_eq!(
            merged.matches("TAG+=").count(),
            1,
            "grant rule is not duplicated:\n{merged}"
        );
        assert_eq!(merged.lines().count(), 3);
    }

    #[test]
    fn falls_back_to_all_rules_without_vendor_id() {
        let setup = UdevSetup::all();
        assert_eq!(setup.rules(), ALL_UDEV_RULES);
        assert!(setup.rules().contains("3434"));
        assert!(setup.rules().contains("3554"));
    }
}
