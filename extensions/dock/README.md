<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="../../assets/branding/logos/fluctus-mark-on-dark.svg" />
  <img src="../../assets/branding/logos/fluctus-mark-on-light.svg" alt="Fluctus" width="112" />
</picture>

# Fluctus Dock

**A macOS-style task manager for your KDE Plasma 6.8+ panel**

</div>

<p align="center">
  <img src="assets/fluctus-dock-demo.webp" alt="Fluctus Dock on a Plasma panel: icons swell under the pointer and show live window previews" width="100%">
</p>

Fluctus Dock replaces the task manager in your panel. Icons swell as your pointer glides over them, bounce when an app launches or wants attention, and settle back. Once the dock is still, it stops animating and uses no CPU. It's a compiled Plasma applet, so pinning, grouping, jump lists and Meta+1…9 work the way they do in Plasma's own task manager.

## Features

- **Magnification and bounce.** Three wave shapes (raised cosine, quintic, Gaussian), adjustable zoom and width, and a bounce for launching apps and apps that need attention.
- **Sized for your panel.** Icons and zoom headroom scale to the panel on any screen edge, so nothing gets clipped on Wayland.
- **Respects your theme.** The dock starts in **Default (Panel)** mode, where your Plasma theme or Panel Colorizer keeps drawing the background and blur.
- **Glass backgrounds.** Liquid Glass, Frosted, Acrylic, Clear or Solid, each with its own tint, opacity, corners, outline, shadow and rim light. With [Fluctus Glass](../glass/README.md) running, Liquid Glass refracts the windows behind the dock.
- **Presets.** Ready-made looks (macOS Tahoe, macOS Sequoia, Glass Capsule, Plasma Native, Midnight Solid, Neon Aurora, Paper, Floating Icons) with live previews. You choose which parts of a preset to apply.
- **Only the dock.** Optionally hide the panel's own frame, blur and shadow. They come back when you turn the option off or remove the widget.
- **The task manager basics:**
  - Pin and unpin from the context menu (per activity too), by dragging apps on, or by dragging pinned icons off.
  - Drag to reorder, and drop files onto apps. Holding a dragged file over an app for half a second raises its window.
  - Audio and mute badges, unread counts and progress bars.
  - Jump lists, virtual desktops and window actions in the context menu.
  - Live window previews and media controls in tooltips, and a picker for apps with several windows.
  - Meta+1…9 activates, and cycles through, the first nine apps.

## Install

From the repository root, `just install` installs all of Fluctus. For the dock alone:

```bash
just dock install
```

Then right-click your panel, choose **Add Widgets…** and add **Fluctus Dock**, or add the ready-made **Fluctus Dock Panel** through **Add Panel**.

To update after pulling new code, run `just dock update`. It rebuilds, reinstalls and asks before restarting plasmashell (`restart=yes` or `restart=no` skip the question). It also moves panels that still use the dock's pre-0.2 id over to the current one, settings included.

## Settings

Right-click the dock and choose **Configure Fluctus Dock…**:

| Page | What's there |
| --- | --- |
| Presets | Ready-made looks, and which parts of them to apply |
| Appearance | A live preview, *Hide the panel behind the dock*, background, material, colour, shape and running indicators |
| Size & Spacing | A panel height calculator, icon size, spacing and padding |
| Magnification | Zoomed size, wave width and shape |
| Animations | Animation speed, reduced motion, and the bounce |
| Behavior | Which windows show, click actions, pinned apps, tooltips, previews and badges |
| Context Menu | What the right-click menu offers |

## Troubleshooting

**Using Panel Colorizer?** Keep the background on **Default (Panel)**. Fluctus then draws no background of its own and leaves the panel's blur alone.

**Glass disappears when a window touches the panel?** That's the panel's **Adaptive** opacity: Plasma then draws the panel and its widgets' popups (the calendar, for example) solid. Set the panel's **Opacity** to **Translucent** in the panel settings, or press **Make Translucent** on the dock's **Appearance** page.

## What it costs

The dock itself adds no measurable plasmashell CPU or memory for Liquid Glass. The glass is drawn by the KWin effect, which doesn't redraw it while nothing around the dock changes. In our reference measurement it took about 2.5% of one CPU core while a window touching the dock animated, and 5–6% while something moved behind or over the dock, plus 0.5–2.8 W of GPU power ([measurements](../glass/README.md#what-it-costs)).

## Developing

How the dock works, and the rules that keep it smooth, are in [docs/dock/](../../docs/dock/architecture.md).

Licensed under [Apache-2.0](../../LICENSE).
