# Fluctus Battery

**Every battery you own in one Plasma widget, on Liquid Glass**

<p align="center">
  <img src="assets/fluctus-battery-demo.webp" alt="Fluctus Battery showing a wireless mouse that gets plugged in and charges from 0% to 100%" width="680">
</p>

Fluctus Battery shows your laptop, phone, earbuds, mice, keyboards and controllers side by side, including devices with several cells, like earbuds with a left bud, a right bud and a case. It reads them through the kernel, UPower, Bluetooth, KDE Connect and, for receivers that skip the standards, the vendor's own protocol, all through [scintilla](../../crates/scintilla/README.md). Requires KDE Plasma 6.8+.

## Styles

Pick one on the **Presets** settings page, then fine-tune it on **Appearance**:

| Preset | Layout | Surface |
| --- | --- | --- |
| **Fluctus** | A title and a list: each device with its charge on a slim bar | Liquid Glass |
| **macOS Tahoe** | A grid of charge rings with the device in the middle | Liquid Glass |
| **macOS Sequoia** | The same rings | Frosted, the look macOS had before Liquid Glass |

Levels are green, then yellow below your *Low* level and red below *Critical* (both on the **Behavior** page). A charging device shows a lightning bolt. For earbuds, the headline is the emptier bud, so a full case doesn't hide a bud that's about to die.

## Install

```bash
just battery install
just battery preview   # the installed widget in its own window
```

Then right-click your panel, choose **Add Widgets…** and add **Fluctus Battery**. `just install` at the repository root installs it along with the rest of Fluctus.

## Without Fluctus Glass

Liquid Glass comes from [Fluctus Glass](../glass/README.md), a KWin effect. Without it, the widget still loads and uses **Frosted** glass; the settings say so and offer to install or turn on the effect.

## Receivers that need permission

Receivers and headset dongles from Keychron, Logitech, Razer, Corsair, SteelSeries, HyperX, Jabra, Audeze and the other vendors in [scintilla's Hall of Shame](../../crates/scintilla/HALL-OF-SHAME.md) only report their battery to apps allowed to talk to them. `just battery install` installs a udev rule (`lib/udev/rules.d/70-scintilla.rules`) that allows the logged-in user, and never covers keyboard interfaces.

If the rule is missing, for example because you installed to a prefix udev doesn't read, the device shows *Needs access*. The **Devices** settings page explains why and offers a one-line command that adds the rules to `/etc/udev/rules.d/71-scintilla-local.rules` without replacing anything already there.

Some devices are still unreliable. A Keychron M6 on a Link-KM receiver is identified by name, but its battery level hasn't yet been confirmed against Keychron's own app.

## Developing

How the widget is built: [docs/battery/architecture.md](../../docs/battery/architecture.md).

Licensed under [Apache-2.0](../../LICENSE).
