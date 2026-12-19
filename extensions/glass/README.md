# Fluctus Glass

**Real Liquid Glass for KDE Plasma: a KWin effect that bends the light behind your windows**

Blur turns what's behind a surface into fog. Fluctus Glass treats the surface as a lens: its edges refract what's behind them, colours split slightly at the rim, a soft highlight follows your pointer, and the centre stays clear. The compositor draws it, so it refracts other windows as well as your wallpaper.

You can use it in two ways, or both at once:

- **On request.** Apps and widgets ask for glass on the parts of their windows that should be glass. Fluctus Dock, Battery and Updater do this, and so can any app through the [glass client](../../libs/glassclient/README.md).
- **Global mode.** Liquid Glass replaces blur everywhere you choose: app windows, title bars, menus and popups, panels, notifications.

## Install

You need KWin's development files and Rust (on Arch, the `kwin` and `rust` packages). From the repository root:

```bash
just glass install    # build and install (asks for sudo)
just glass enable     # turn it on now and at every login
```

You can also turn it on in **System Settings → Desktop Effects → Fluctus Glass**, where its settings live too.

**After every KWin update, run `just glass update`, then log out and back in.** The effect is built against KWin's private headers, so a build for an older KWin won't load, and KWin only loads a new build at login.

## Settings

- **Global mode.** Glass in place of blur, per category: app windows, title bars, menus and popups (including Plasma's applet popups, like the calendar), panels and docks, notifications and on-screen displays. Window-class lists let you exclude apps or force glass on them. With global mode on, Fluctus Glass handles Wayland blur requests itself, so you can usually turn off KDE's own **Blur** effect. Windows global mode leaves alone (unchecked categories, excluded classes, X11 apps) then get no blur at all.
- **Shape.** Corner radius for windows, menus and panels, or follow each window's own shape.
- **Material.** Intensity, refraction, thickness, magnification, colour fringing, frost, saturation, brightness, tint, edge highlight and shading, sheen.
- **Pointer.** A light and a lens that follow the pointer, and how far the lens bulges.

**Glass gone from the panel or the calendar?** Set the panel's **Opacity** to **Translucent** (right-click the panel, then **Show Panel Configuration**). With **Adaptive**, the default, Plasma draws the panel and its popups solid whenever a window touches the panel; with **Opaque** it always does. A solid surface has nothing behind it to refract.

## What it costs

Measured on 30 November 2026 on a Ryzen 7 7700 with an RTX 5060 Ti, with the Fluctus Dock as the only glass, against KWin's stock blur in the same place:

| While… | Extra KWin CPU (one core) | Extra GPU power |
| --- | --- | --- |
| nothing changes next to the glass | none, the glass isn't redrawn | none |
| a window touching the glass animates | 2.6% | 0.5 W |
| a window is dragged behind the glass | 5.1% | 1.9 W |
| a video plays behind the glass | 5.7% | 2.8 W |
| the pointer moves over the glass | 4.9% | 2.4 W |

Memory, VRAM and plasmashell CPU didn't change measurably. Method and raw data: [docs/glass/performance.md](../../docs/glass/performance.md).

## Glass in your own app

Apps stay in charge of their own surfaces: they can turn glass on or off per area, pick a preset (`liquid` or `crystal`), tune any parameter, ask for plain blur instead, or opt an area out, even in global mode. From QML:

```qml
import Kogical.FluctusGlass

GlassArea {
    anchors.fill: parent
    radius: 24
    intensity: 0.8      // 0..2
}
```

C++ and the full parameter list are in the [glass client README](../../libs/glassclient/README.md). When Fluctus Glass isn't running, the same request falls back to KWin's normal blur.

## Developing

`just glass nested` runs a fresh build in a throwaway nested KWin, leaving your session alone. How the effect works is in [docs/glass/](../../docs/glass/effect.md).

Fluctus Glass is licensed under [GPL-3.0-or-later](LICENSE) because it links KWin. The client library and the renderer are Apache-2.0.
