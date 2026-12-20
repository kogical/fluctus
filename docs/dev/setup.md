# Setup and the everyday loop

Verified: 2026-12-20 · Covers: `justfile`, `scripts/bash/setup.sh`, `scripts/ts/src/doctor`, `scripts/ts/src/install`, `scripts/ts/src/wizard`, `CMakePresets.json`, `flake.nix`, `packaging/arch`

How to get a machine building Fluctus, and the commands used every day.

## Machine

- You need Plasma 6.8+, Qt 6.8+, CMake 3.29+, Ninja, a C++23 compiler, Rust (edition 2024; with rustup, `rust-toolchain.toml` picks the version CI uses), `just` and Bun 1.5+ (every recipe runs a TypeScript script; see [scripts.md](scripts.md)). The root `README.md` has the Arch package list; CI's list is in `.github/workflows/ci.yml`.
- On a fresh machine, `scripts/bash/setup.sh` checks the bootstrap tools (`git`, `just`, Bun 1.5+); `--install` installs them and launches `just wizard` (which checks/installs remaining build deps on Arch).
- `just doctor` (`scripts/ts/src/doctor/cli.ts`) checks tools and libraries, prints the `pacman`, `apt` or `dnf` line for anything missing, and spots a Fluctus Glass left stale by a KWin upgrade.
- Without KWin development files, `just install` still installs the applets and says why the effect was skipped.
- Nix: `nix build` (`flake.nix`). Arch packages: `makepkg -si` in `packaging/arch/fluctus` (latest release) or `packaging/arch/fluctus-git` (`main`).

## Everyday commands

Run from anywhere in the repository; `just` lists every recipe by topic, and `just help <recipe>` says what one does before running it. Component recipes run as `just dock test`.

| Task | Command |
| --- | --- |
| Interactive extension manager and setup wizard | `just wizard` (`--boring`, `--json`, `--dry-run`) |
| Build everything | `just build` |
| Format | `just fmt` |
| Run every test (scripts, Rust, then C++) | `just test` |
| C++ tests under ASan + UBSan | `just test-san` |
| Formatting, lints and types (scripts, `docs/`, clang-tidy, clippy) | `just lint` |
| Check `docs/` | `just docs-check` |
| What CI runs | `just ci` |
| Move to the newest release, rebuild, reinstall, restart plasmashell | `just update` (`channel=stable` or `main`, `restart=ask`, `yes` or `no`; see [releases.md](releases.md)) |
| One component | `just dock update`, `just battery update`, `just media update`, `just updater update`, `just glass update` |
| An installed applet in its own window | `just dock preview` (also `battery`, `media`, `updater`) |
| The fresh effect in a throwaway nested KWin | `just glass nested` |
| Re-run CMake after adding files or options | `just reconfigure` |

Run `just fmt && just test`, and `just test-san` after touching `extensions/dock/src/core/`, `extensions/dock/src/quick/`, `extensions/glass/src/` or `libs/`, before calling a change done.

## Settings

- `FLUCTUS_PREFIX` (default `/usr`) and `FLUCTUS_PRESET` (default `release`; also `debug`, `debug-asan-ubsan`) come from the environment; see `scripts/ts/src/lib/paths.ts`.
- Never build as root. Install steps use `sudo` only when the prefix isn't writable.

## Installing over a running session

- Install only through the justfiles. `scripts/ts/src/install/` records each component's files and installed version in `$XDG_STATE_HOME/com.kogical.fluctus/<component>.{manifest,version}` and unlinks the previous files before installing, because plasmashell and KWin keep plugins memory-mapped.
- Uninstall prunes only directories named `com.kogical.*` or `Kogical`.
- After `just glass update` the running KWin still executes the effect it loaded at login (`just glass reload` restarts the effect, not its code). Test new effect or `crates/liquidglass` code after logging out and in, or in `just glass nested`, and never report a live result for a new effect build without that.
- After a KWin upgrade, rebuild the effect: it is built against KWin's private headers and an old build won't load.

## Humans in the loop

Hardware steps (waking a mouse, plugging a receiver in, a password prompt) need a person who may not be watching. Do the work that doesn't need them first, then ask for all such steps together, with exact instructions and a time window. A step that needed a person and didn't happen is reported as not done.
