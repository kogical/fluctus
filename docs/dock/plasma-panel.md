# Living inside a Plasma panel

Verified: 2026-12-22 · Covers: `extensions/dock/src/quick/BlurRegionController.cpp`, `extensions/dock/src/quick/DockLayoutItem.cpp`, `extensions/dock/src/backend/FluctusApplet.cpp`, `extensions/dock/src/backend/ShortcutManager.cpp`, `extensions/dock/package/metadata.json`, `extensions/dock/package/contents/ui/main.qml`, `extensions/dock/package/contents/config/main.xml`, `extensions/dock/layout-templates`

What Plasma 6.8 on Wayland lets a panel applet do, and how the dock works within it.

## Being a task manager

- `extensions/dock/package/metadata.json` declares `X-Plasma-Provides: org.kde.plasma.multitasking`, and `main.qml` exposes `activateTaskAtIndex(index)`, so Plasma treats the dock as its task manager.
- `ShortcutManager` registers Plasma's stock `activate task manager entry N` actions under `plasmashell`, so the user's Meta+1…9 bindings carry over. It is one object per process, holding `QPointer`s to every dock, and routes a shortcut to the dock on the pointer's screen, then the one on the primary screen, then the first one registered.
- `DockLayoutItem` calls `tasksModel.requestPublishDelegateGeometry` with each task's resting slot rectangle in global coordinates, never the magnified one, so KWin's minimize animation aims at the right place. It republishes when tasks settle, move or the panel moves.
- With *unhide on attention*, an urgent task sets the applet's status to `NeedsAttentionStatus`, which reveals auto-hiding panels.

## Headroom and clipping

- On Wayland the panel is one window (`PanelView`) and nothing draws outside it. Magnified and bouncing icons must fit in the panel's thickness; the settings show the recommended thickness from [physics.md](physics.md).
- `Plasmoid.constraintHints: Plasmoid.CanFillArea` lets clicks at the very screen edge reach the icons.
- Panels set to *dodge windows* use the whole panel rectangle, so windows close to the edge hide the dock even when they only touch the empty headroom. That's a Plasma limitation.
- The ready-made *Fluctus Dock Panel* is a layout template in `extensions/dock/layout-templates/` (`KPackageStructure: Plasma/LayoutTemplate`): a centred, fit-to-content panel that dodges windows, with room for magnification and bounce.

## Blur, contrast and the panel background

- `backgroundMode` 0, *Default (Panel)*, is the default: the dock draws no pill and `blurEnabled` stays false, so Plasma's `PanelView` and Panel Colorizer keep full control of the panel window.
- In the pill modes, `BlurRegionController` sets a rounded blur and contrast region through `KWindowEffects`. `PanelView` resets blur on resize, theme, opacity and edit-mode changes (last call wins), so the controller re-applies on window geometry, screen, visibility, background hint and theme changes. `PanelView` also resets it when its floating animation ends, at every login and without any signal, so the controller sends the region once more after things settle (`m_confirmTimer`) and requests a frame, because the compositor only takes a region over with the next commit.
- It records what it enabled (`m_appliedBlur`, `m_appliedContrast`) and only turns blur or contrast off if Fluctus turned it on. Never call `enableBlurBehind(…, false)` or `enableBackgroundContrast(…, false)` otherwise: it would remove Plasma's own panel blur.
- *Hide the panel behind the dock* (`FluctusApplet::setHidePanelBackground`) removes the panel's frame, blur and shadow, and `restorePanelBackground()` puts them back when the option is turned off or the widget is removed. When Panel Colorizer manages the background, the dock leaves it alone.
- With Fluctus Glass running, the pill's glass is requested by `DockLayoutItem` through `GlassRequest`; see [glass/effect.md](../glass/effect.md).
- A panel whose opacity is Adaptive or Opaque draws itself and its popups solid whenever Plasma decides to, and glass disappears. The Appearance page explains this and offers *Make Translucent*.
