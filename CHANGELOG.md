# Changelog

Every release of Fluctus, newest first. Versions follow [Semantic Versioning](https://semver.org).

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
