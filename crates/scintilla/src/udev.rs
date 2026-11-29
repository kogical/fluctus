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

/// Default udev rules filename shipped with `scintilla`.
pub const UDEV_RULES_FILENAME: &str = "70-scintilla.rules";

/// Standard Linux system path where `scintilla`'s udev rules should be installed.
pub const UDEV_RULES_PATH: &str = "/etc/udev/rules.d/70-scintilla.rules";

/// Complete udev ruleset shipped with `scintilla` covering every supported HID vendor.
pub const ALL_UDEV_RULES: &str = include_str!("../udev/70-scintilla.rules");

/// Outcome of calling [`try_apply`] or [`try_apply_all`] behind a UI button press.
#[derive(Debug, Clone, PartialEq, Eq)]
#[cfg_attr(feature = "serde", derive(Serialize, Deserialize))]
pub enum UdevApplyOutcome {
    /// Rules were written to `/etc/udev/rules.d/70-scintilla.rules` and `udev` was reloaded.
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
             Installing this udev rule grants your active desktop session read-only access \
             to battery telemetry without root privileges. You only need to do this once."
        );

        let install_command = format!(
            "sudo tee {UDEV_RULES_PATH} <<'EOF'\n{rules}EOF\n\
             sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=hidraw"
        );

        let learn_more_text = format!(
            "Why this is needed\n\
             Linux protects /dev/hidraw* nodes so arbitrary apps cannot talk to USB receivers. \
             A udev `uaccess` rule grants only your active desktop session permission to query \
             battery status — you only need to set this up once.\n\n\
             Manual setup\n\
             1. Save the rule below to {UDEV_RULES_PATH}:\n\n\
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
        "{comment}KERNEL==\"hidraw*\", SUBSYSTEM==\"hidraw\", ATTRS{{idVendor}}==\"{vendor_id:04x}\", TAG+=\"uaccess\"\n"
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

        let script = format!(
            "cat > {UDEV_RULES_PATH} && chmod 0644 {UDEV_RULES_PATH} && \
             udevadm control --reload-rules && udevadm trigger --subsystem-match=hidraw"
        );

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

        // pkexec exits with 126 when the user dismisses/cancels the Polkit auth dialog.
        if output.status.code() == Some(126) {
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
        let setup = UdevSetup::for_device(
            "Keychron M6",
            Some(0x3434),
            Some(Path::new("/dev/hidraw3")),
        );
        assert!(setup.summary().contains("Keychron M6"));
        assert!(setup.guide_text().contains("once"));
        assert!(setup.guide_text().contains("/dev/hidraw3"));
        assert!(setup.rules().contains("ATTRS{idVendor}==\"3434\""));
        assert!(setup.rules().contains("TAG+=\"uaccess\""));
        assert!(setup.install_command().contains("udevadm control --reload-rules"));
        assert!(setup.learn_more_text().contains(UDEV_RULES_PATH));
    }

    #[test]
    fn falls_back_to_all_rules_without_vendor_id() {
        let setup = UdevSetup::all();
        assert_eq!(setup.rules(), ALL_UDEV_RULES);
        assert!(setup.rules().contains("3434"));
        assert!(setup.rules().contains("3554"));
    }
}
