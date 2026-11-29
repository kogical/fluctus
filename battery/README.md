# Fluctus Battery

A battery widget (`com.kogical.fluctus.battery`) for KDE Plasma 6.8+: your laptop, phone,
earbuds, mice, keyboards and controllers in one place, on Liquid Glass. Built in C++23 on top of
[`scintilla`](../crates/scintilla/README.md).

## Styles

Pick one on the **Presets** settings page, then fine-tune on **Appearance**:

| Preset | Layout | Glass |
| --- | --- | --- |
| **Fluctus** | A title and a list: each device with its charge on a slim bar | Liquid Glass |
| **macOS Tahoe** | A grid of charge rings with the device in the middle | Liquid Glass |
| **macOS Sequoia** | The same rings | Frosted, the look macOS had before Liquid Glass |

Levels are green, then yellow below the *Low* level and red below *Critical* (both on the
**Behavior** page). A charging device shows a lightning bolt.

## Without Fluctus Glass

Real Liquid Glass comes from [Fluctus Glass](../glass/README.md), a KWin effect. Without it,
or without its `Kogical.FluctusGlass` QML module, the widget still loads and uses **Frosted**
glass. The settings say so and offer to install or turn on the effect. See
[docs/preferences-guidelines.md](../docs/preferences-guidelines.md#problems-and-fallbacks).

## Receivers that need permission

Receivers and headset dongles from Keychron, Logitech, Razer, Corsair, SteelSeries, HyperX,
Jabra, Audeze and the other vendors in [scintilla's list](../crates/scintilla/HALL-OF-SHAME.md)
only report their battery to apps allowed to talk to them. `just battery install` installs a
udev rule (`lib/udev/rules.d/70-scintilla.rules`) that allows the logged-in user, and never
for keyboard interfaces. If it is missing, for example with a prefix udev does not read, the
affected device shows *"Needs access"*, and the **Devices** settings page explains the fix and
offers a one-line command. That command adds the rules to
`/etc/udev/rules.d/71-scintilla-local.rules` without replacing anything already installed.

A Keychron M6 on a Link-KM receiver is listed by name. It used to ignore battery requests
through that receiver (even Keychron's own Launcher's); on 2026-11-29 it answered and reported a
level, which still has to be confirmed against the Launcher (see
[scintilla's notes](../crates/scintilla/HALL-OF-SHAME.md)).

## Build & Install

```bash
just battery build
just battery test
just battery install
just battery preview   # the installed widget in its own window
```
