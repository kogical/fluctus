<p align="center">
  <img src="assets/branding/banners/fluctus-banner-links.svg" alt="Fluctus: a family of extensions for KDE Plasma" width="100%">
</p>

<p align="center">
  A fluid dock, a battery widget, a media widget, an update widget and real Liquid Glass for KDE Plasma 6.8+.
</p>

<p align="center">
  <a href="#showcase">Showcase</a> |
  <a href="#install">Install</a> |
  <a href="#keeping-it-up-to-date">Updating</a> |
  <a href="docs/README.md">Docs</a> |
  <a href="#license">License</a>
</p>

<div align="center">

[![CI](https://github.com/kogical/fluctus/actions/workflows/ci.yml/badge.svg)](https://github.com/kogical/fluctus/actions/workflows/ci.yml)
[![KDE Plasma](https://img.shields.io/badge/KDE%20Plasma-6.8%2B-1D99F3?logo=kde&logoColor=white)](https://kde.org/plasma-desktop/)
[![Wayland](https://img.shields.io/badge/Wayland-Native-FFBC00?logo=wayland&logoColor=black)](https://wayland.freedesktop.org/)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache--2.0-green.svg)](LICENSE)

</div>

Fluctus is a small family of KDE Plasma extensions with one goal: a desktop that moves smoothly and looks like it's made of glass. Icons swell under your pointer and settle back, the glass behind them bends the windows underneath, and once everything stops moving, nothing keeps running.

| | What you get | More |
| --- | --- | --- |
| **Fluctus Dock** | A task manager for your panel with macOS-style magnification, launch bounce, badges, window previews and glass backgrounds. | [dock/](extensions/dock/README.md) |
| **Fluctus Battery** | Your laptop, phone, earbuds (left, right and case), mice, keyboards and controllers in one widget. | [battery/](extensions/battery/README.md) |
| **Fluctus Media** | What's playing in any app, as a card that reshapes to fit, or a list when several are playing. | [media/](extensions/media/README.md) |
| **Fluctus Updater** | `pacman`, `paru` and Flatpak updates on Arch Linux, with security tracking and a mascot who takes your backlog personally. | [updater/](extensions/updater/README.md) |
| **Fluctus Glass** | A KWin effect that draws real Liquid Glass (refraction, lensing, colour fringing) behind the windows that ask for it, or in place of blur everywhere. | [glass/](extensions/glass/README.md) |

For developers there are also a [glass client library](libs/glassclient/README.md) so any app can ask for glass, a [Qt Quick glass material](libs/liquidglass-qml/README.md), the [Rust renderer](crates/liquidglass/README.md) behind Fluctus Glass, and [scintilla](crates/scintilla/README.md), a standalone Rust crate that finds devices and reads their batteries.

## Showcase

<p align="center">
  <img src="extensions/dock/assets/fluctus-dock-demo.webp" alt="Fluctus Dock on a Plasma panel: icons swell under the pointer and show live window previews" width="48.4%"><img src="assets/showcase/spacer.svg" alt="" width="3%"><img src="extensions/dock/assets/fluctus-dock-ripple-demo.webp" alt="Fluctus Dock: a progress bar fills under the Dolphin icon and in its preview, and the preview's glass ripples when the copy is done" width="48.4%"><br>
  <a href="extensions/dock/README.md"><img src="extensions/dock/assets/fluctus-dock-caption.svg" alt="Fluctus Dock" width="99.8%"></a>
</p>

<p align="center">
  <img src="extensions/battery/assets/fluctus-battery-demo.webp" alt="Fluctus Battery showing a wireless mouse that gets plugged in and charges from 0% to 100%" width="48.4%"><img src="assets/showcase/spacer.svg" alt="" width="3%"><img src="extensions/updater/assets/fluctus-updater-demo.webp" alt="Fluctus Updater installing three pacman updates while Edek the cat munches through them, then goes to sleep" width="48.4%"><br>
  <a href="extensions/battery/README.md"><img src="extensions/battery/assets/fluctus-battery-caption.svg" alt="Fluctus Battery" width="48.4%"></a><img src="assets/showcase/spacer.svg" alt="" width="3%"><a href="extensions/updater/README.md"><img src="extensions/updater/assets/fluctus-updater-caption.svg" alt="Fluctus Updater" width="48.4%"></a>
</p>

## Install

Fluctus runs on KDE Plasma 6.8+ and Qt 6.8+. To try it out with the interactive wizard:

```bash
git clone https://github.com/kogical/fluctus.git
cd fluctus
./scripts/bash/setup.sh --install
```

`setup.sh --install` installs `git`, [`just`](https://github.com/casey/just) and [Bun](https://bun.sh) 1.5+ if they are missing, then opens `just wizard`. The wizard checks your build tools and libraries (installing missing packages on Arch Linux, or printing the `apt` or `dnf` command elsewhere), lets you pick the stable release or `main`, and builds and installs the extensions you check. Already have `just` and Bun 1.5+? Run `just wizard` directly.

Right-click your panel, choose **Add Widgets…**, and add **Fluctus Dock**, **Fluctus Battery**, **Fluctus Media** or **Fluctus Updater**. If you installed **Fluctus Glass**, log out and back in so KWin loads it.

<details>
<summary>Manual install (dependencies and direct commands)</summary>

You need CMake, Ninja, a C++23 compiler, Rust, `just` and Bun 1.5+. On Arch Linux:

```bash
sudo pacman -S --needed base-devel cmake ninja just rust extra-cmake-modules \
    qt6-base qt6-declarative qt6-shadertools libplasma plasma-activities-stats plasma-workspace kwin \
    kcoreaddons kconfig ki18n kitemmodels kwindowsystem kglobalaccel kservice kio kcmutils pulseaudio-qt vulkan-headers
```

If your distribution's Bun is older than 1.5, install it from [bun.sh](https://bun.sh). Then from the repository root:

```bash
just install          # builds and installs everything (asks for sudo)
just glass enable     # turns on Fluctus Glass
```

</details>

Something missing? `just doctor` checks your tools and libraries, prints the `pacman`, `apt` or `dnf` command for whatever is missing, and notices a Fluctus Glass left behind by a KWin upgrade. Without KWin's development files, `just install` still installs the four widgets and tells you why it skipped the glass effect.

Installing Fluctus Battery also adds a udev rule so it can read receivers from vendors that skip the standard battery interfaces ([details](extensions/battery/README.md#receivers-that-need-permission)).

Arch users can build a package instead: `makepkg -si` in `packaging/arch/fluctus` builds the latest release, in `packaging/arch/fluctus-git` the `main` branch. Nix users can run `nix build`.

## Keeping it up to date

Run `just wizard` to add or remove extensions, update installed ones, or switch between `stable` and `main`. From the command line:

```bash
just update                # move to the newest release, rebuild, reinstall, offer to restart plasmashell
just update channel=main   # follow the main branch instead: newer changes, less tested
```

`just update` remembers the channel. It only moves a clean checkout of `main` or of a release; on another branch, or with local changes, it rebuilds what you have. `just version` prints the version you are running.

After a KWin update, run `just glass update` and log out and back in: KWin only loads a new Fluctus Glass at login. `just uninstall` removes everything Fluctus installed.

## Contributing

The developer docs start at [docs/README.md](docs/README.md). Agents read [AGENTS.md](AGENTS.md) first.

## License

Everything is [Apache-2.0](LICENSE), except Fluctus Glass (`extensions/glass/`), which is [GPL-3.0-or-later](extensions/glass/LICENSE) because it links KWin, and scintilla (`crates/scintilla/`), which is Apache-2.0 OR MIT. The glass client and the renderer stay Apache-2.0, so any app can use them.
