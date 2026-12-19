# Device permissions (udev)

Verified: 2026-12-17 · Covers: `crates/scintilla/udev/70-scintilla.rules`, `crates/scintilla/src/udev.rs`, `crates/scintilla/src/ffi.rs`, `extensions/battery/CMakeLists.txt`

Which device access needs a udev rule, what the shipped rule allows, and how a UI helps the user add one.

## What needs a rule

- sysfs, UPower, BlueZ, KDE Connect, GSConnect and NUT work unprivileged.
- Direct `/dev/hidraw*` access (the HID Power/Battery pages and every hidraw vendor driver) needs read and write access to the node. Without it the device is still returned, as `Unavailable { reason: PermissionDenied { path } }`.

## The shipped rule

- `udev/70-scintilla.rules` is installed to `/usr/lib/udev/rules.d/` by packages and by `just battery install` (`extensions/battery/CMakeLists.txt`, under `lib/udev/rules.d` of the prefix).
- It works in two steps, because udev requires all `ATTRS` keys of one rule to match the same parent device: first it marks hidraw nodes of supported vendors with `SCINTILLA_HID=1`, then it grants the active session access to marked nodes whose interface is not a boot keyboard (`bInterfaceProtocol` 01). No session process can read raw keystrokes through it.
- Manual install: copy the file, then `sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=hidraw`.

## Rules a user adds

- Rules added from a UI are merged into `/etc/udev/rules.d/71-scintilla-local.rules`. Never write `/etc/udev/rules.d/70-scintilla.rules`: a file in `/etc` with the packaged name replaces the packaged file entirely.
- In Rust, `device.udev_setup()` (or `err.udev_setup()`) returns a `UdevSetup` with `summary()`, `guide_text()`, `rules()`, `install_command()`, `learn_more_text()` and `can_apply()`. `udev::try_apply(rules)` installs them through Polkit (`pkexec`) and returns `Applied`, `Cancelled`, `Unsupported` or `Failed`.
- Over the C ABI: the same fields under `"udev_setup"` in `scintilla_client_discover_json()`, `scintilla_apply_udev_rules(client, rules_or_null)`, and `scintilla_udev_install_command()` for a copyable command covering every vendor. Fluctus Battery shows that command on its Devices page.
