# Updater architecture

Verified: 2026-12-19 · Covers: `extensions/updater/src`, `extensions/updater/package`, `extensions/updater/packs`, `extensions/updater/tests`

How Fluctus Updater finds pending updates without root, decides what's worth showing, and picks the mascot's mood.

## Layers

| Layer | Path | What it holds |
| --- | --- | --- |
| Core | `extensions/updater/src/core/` | Headless logic: `ArchVersion` (ALPM `vercmp`), `PacmanLogParser` (last upgrade, installs in progress, reboot detection), `PackageFilter` (what's notable), `MoodEngine` (mood, staleness, circuit breaker), `MascotPack` (pack model and sprite fallback). Tested by `test_updater_core`. |
| Backend | `extensions/updater/src/backend/` | `UpdaterApplet`, `UpdateChecker` (runs the check commands, fetches the security feed), `SystemWatchers` (file and journal watchers), `UpdateListModel`, `PackManager` (built-in and imported packs). |
| QML | `extensions/updater/package/contents/ui/` | Compact and full views, `MascotView`, update rows and the settings pages, including a Preview page that plays every mood. |
| Packs | `extensions/updater/packs/` | The built-in mascot packs (`cat`, `edek`, `robot`, `minimal`), embedded through `packs.qrc`. |

## Finding updates

- `UpdateChecker` runs `checkupdates` (repo updates, no root), `paru -Qua` (AUR) and `flatpak remote-ls --updates` for the system and user installations, each only if the tool is installed and enabled. It runs on a timer (`checkIntervalMinutes`) and shortly after an update finishes.
- It matches pending packages against the Arch Security Tracker (`https://security.archlinux.org/json`).
- Nothing polls while idle. `SystemWatchers` watches pacman's `db.lck` and `pacman.log` with `QFileSystemWatcher`, and Flatpak deploys through the systemd journal (`sd_journal_get_fd()` on a `QSocketNotifier`). The package cache is scanned only while pacman holds the lock, to show download and install progress.
- `PacmanLogParser::detectRebootRequired` compares the running kernel with installed modules and the log since boot, which drives the *reboot waiting* state.

## Deciding what's notable

`PackageFilter` hides dependency libraries and pkgrel-only rebuilds, always keeps kernels, drivers, the desktop stack and security-relevant packages, promotes any library with a matched CVE fix, and collapses families (`plasma-*`, `kf6-*`, `qt6-*`) when three or more update together. Notable entries sort by severity first.

## Mood

`MoodEngine` turns pending counts, days since the last upgrade, security severity and the install state into one of seven moods plus *reboot*, and trips a circuit breaker (`dramatic`) when the backlog is huge. Thresholds are settings with defaults in `UpdaterTypes.hpp`. The pack format and fallbacks are in [mascot-packs.md](mascot-packs.md).

## Testing without updates

Every external input can be overridden from the environment, which is how the tests and a manual preview run on an up-to-date machine:

| Variable | Replaces |
| --- | --- |
| `FLUCTUS_UPDATER_CHECKUPDATES_CMD`, `FLUCTUS_UPDATER_AUR_CMD`, `FLUCTUS_UPDATER_FLATPAK_CMD` | The check commands (a shell command printing their output) |
| `FLUCTUS_UPDATER_SECURITY_URL` | The security feed (`disabled` turns it off) |
| `FLUCTUS_UPDATER_PACMAN_DIR`, `FLUCTUS_UPDATER_PACMAN_LOG`, `FLUCTUS_UPDATER_PACMAN_CACHE`, `FLUCTUS_UPDATER_MODULES_DIR` | pacman's database, log, cache and the kernel modules directory |
| `FLUCTUS_UPDATER_DISABLE_JOURNAL` | Turns off the journal watcher |
| `FLUCTUS_UPDATER_PACKS_DIR` | Where imported packs live |

For example: `FLUCTUS_UPDATER_CHECKUPDATES_CMD="printf 'linux 6.12.1-1 -> 6.13.0-1\n'" FLUCTUS_UPDATER_SECURITY_URL=disabled plasmawindowed com.kogical.fluctus.updater`.

## Commands

`just updater test` (core, real inotify and pack import tests), `test-san`, `update`, `preview`.
