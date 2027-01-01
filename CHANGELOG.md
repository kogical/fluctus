# Changelog

Every release of Fluctus, newest first. Versions follow [Semantic Versioning](https://semver.org).

## 0.4.0 - 2027-01-01

After updating, log out and back in: KWin keeps running the old Fluctus Glass until then.

### Added

- **Fluctus Particles (experimental):** a KWin effect that lets snow fall on your desktop and pile up on windows, panels and widgets. It stays behind windows by default and makes way for fullscreen apps. Turn it on in System Settings → Desktop Effects.
- **Fluctus Dock:** drag a pinned app onto another and hold it there to make a stack of both. Off by default; turn it on in the dock's Stacks settings, under Default Settings.

### Fixed

- **Fluctus Glass:** a magnified dock no longer shows a second glass pill behind it. Two identical docks could end up sharing one panel's glass; each now gets its own.
- **Fluctus Dock:** the blur behind the dock stays right after login and after changing the Plasma theme.
- **Fluctus Media:** the hidden panel strip no longer draws "Nothing playing" over the widget next to it.
- `just wizard` no longer stops with `unknown component` when an installed extension isn't in the release it moves to. It skips that extension and says so.
- `just wizard` shows the build step that failed, even when it has scrolled out of the log.
- On a machine without the pinned Rust version, parallel builds no longer break each other's Rust install.

## 0.3.1 - 2026-12-20

### Added

- `just wizard`: interactive extension manager for installing, removing, and updating Fluctus extensions in one checklist, checking build dependencies, switching between `stable` and `main`, and keeping installed extensions aligned on one version.
- `scripts/bash/setup.sh --install`: bootstraps `git`, `just`, and Bun 1.5+ on a fresh machine, then launches `just wizard`.
- `compat/plasma.json`: tracks which KDE Plasma releases Fluctus has been tested on.

### Changed

- Install state (manifests, recorded versions, and update channel) moved from `$XDG_STATE_HOME/fluctus` to `$XDG_STATE_HOME/com.kogical.fluctus`, migrating existing files automatically.
- Building from source needs Rust 1.90 or newer.

## 0.3.0 - 2026-12-19

The first tagged release. Everything below is in it.

### Added

- **Fluctus Dock:** a task manager dock whose icons swell under the pointer, with live window previews in Liquid Glass tooltips, a reworked context menu, and App Stacks: groups of apps on one tile, with their own settings page.
- **Fluctus Glass:** a KWin effect that draws Liquid Glass with real refraction behind windows that ask for it, or in place of blur everywhere, with presets and per-app settings.
- **Fluctus Battery:** battery levels for mice, keyboards and earbuds, including receivers from vendors that skip the standard battery interfaces, with customizable panel indicators.
- **Fluctus Updater:** pending system and Flatpak updates, eaten by Edek the cat.
- **Fluctus Media:** now playing from every MPRIS player, with presets, live previews, Plasma's volume popup on the panel wheel, and an option to hide paused apps.
- `just update` follows the newest release by default; `just update channel=main` follows the main branch. `just version` prints what you are running.

### Changed

- Building from source needs Bun 1.5 or newer.
