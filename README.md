<div align="center">

<img src="docs/branding/logo.svg" alt="Fluctus" width="128" />

# Fluctus

**A fluid dock, a battery widget and real Liquid Glass for KDE Plasma 6.8+**

[![CI](https://github.com/kogical/fluctus/actions/workflows/ci.yml/badge.svg)](https://github.com/kogical/fluctus/actions/workflows/ci.yml)
[![KDE Plasma](https://img.shields.io/badge/KDE%20Plasma-6.8%2B-1D99F3?logo=kde&logoColor=white)](https://kde.org/plasma-desktop/)
[![Wayland](https://img.shields.io/badge/Wayland-Native-FFBC00?logo=wayland&logoColor=black)](https://wayland.freedesktop.org/)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache--2.0-green.svg)](LICENSE)

</div>

Fluctus is a small family of KDE Plasma extensions that share one goal: a desktop that moves
smoothly and looks like it is made of glass, without costing you a single idle CPU cycle.

| | What it is | Read more |
| --- | --- | --- |
| **Fluctus Dock** | A task manager for your panel with macOS-style magnification, bounce, badges, previews and glass backgrounds. | [dock/](dock/README.md) |
| **Fluctus Battery** | A battery widget for your laptop, phone, earbuds, mice, keyboards and controllers, including multi-cell devices (left/right/case), on Liquid Glass. | [battery/](battery/README.md) |
| **Fluctus Updater** | An Arch Linux update widget for `pacman`, `paru` and Flatpak, with security tracking and importable mascot packs. | [updater/](updater/README.md) |
| **Fluctus Glass** | A KWin effect that renders true Liquid Glass (refraction, lensing, dispersion) behind the windows that ask for it, or in place of blur everywhere. | [glass/](glass/README.md) |
| **Glass client** | A tiny Qt/QML library so *any* app or widget can ask for glass on its own terms. | [libs/glassclient/](libs/glassclient/README.md) |
| **Kogical.LiquidGlass** | A drop-in Qt Quick glass material, for apps that draw glass themselves. | [libs/liquidglass/](libs/liquidglass/README.md) |
| **liquidglass** | The Rust rendering engine behind Fluctus Glass. | [crates/liquidglass/](crates/liquidglass/README.md) |
| **scintilla** | A standalone async Rust crate that finds connected devices and reads their batteries (sysfs, UPower, BlueZ, KDE Connect, NUT, HID, vendor protocols). Powers Fluctus Battery. | [crates/scintilla/](crates/scintilla/README.md) |

## Install

You need Plasma 6.8+, Qt 6.8+, CMake, Ninja, a C++23 compiler, Rust and
[`just`](https://github.com/casey/just). On Arch Linux, that is:

```bash
sudo pacman -S --needed base-devel cmake ninja just rust extra-cmake-modules \
    qt6-base qt6-declarative qt6-shadertools libplasma plasma-activities-stats plasma-workspace kwin \
    kcoreaddons kconfig ki18n kitemmodels kwindowsystem kglobalaccel kservice kio kcmutils vulkan-headers
```

Then:

```bash
git clone https://github.com/kogical/fluctus.git
cd fluctus
just install          # builds and installs everything (asks for sudo)
just glass enable     # turns on Fluctus Glass
```

Now right-click your panel → **Add Widgets…** → **Fluctus Dock**, **Fluctus Battery**
or **Fluctus Updater**.

`just install` also installs a udev rule so Fluctus Battery can read the battery of USB and
2.4 GHz receivers from vendors that skip the standard interfaces (see
[battery/](battery/README.md#receivers-that-need-permission)).

Not sure everything is in place? `just doctor` checks the tools and libraries, prints the
`pacman`, `apt` or `dnf` command for anything missing, and says what to run next. It also spots
a Fluctus Glass left behind by a KWin upgrade. No KWin development files? `just install` still
installs the dock, battery and updater, and tells you why it skipped the glass effect.

## Everyday commands

```bash
just                  # list every recipe
just update           # rebuild, reinstall and restart plasmashell
just test             # run every test
just uninstall        # remove everything Fluctus installed
just dock update      # just the dock
just battery update   # just the battery widget
just battery preview  # the installed battery widget in its own window
just updater update   # just the updater widget
just updater preview  # the installed updater widget in its own window
just glass nested     # try the glass effect in a throwaway nested KWin
```

Arch users can also build a package with `cd packaging/arch && makepkg -si`, and Nix users
can run `nix build`.

## Contributing

Start with the [development guide](docs/development.md): how the repository fits together,
how builds share one cache, and how to add a component. [AGENTS.md](AGENTS.md) lists the rules
that keep the dock smooth; please read it before touching `dock/`. All documentation is indexed
in [docs/](docs/README.md).

## License

Everything is [Apache-2.0](LICENSE), except **Fluctus Glass** (`glass/`), which is
[GPL-3.0-or-later](glass/LICENSE) because it links KWin, and **scintilla**
(`crates/scintilla/`), which is Apache-2.0 OR MIT. The glass client and the rendering engine
stay Apache-2.0, so any app can use them.
