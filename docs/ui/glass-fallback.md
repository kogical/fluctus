# Problems and the glass fallback

Verified: 2026-12-22 · Covers: `extensions/dock/package/contents/ui/GlassEffectNotice.qml`, `extensions/dock/package/contents/ui/PopupGlassBackdrop.qml`, `extensions/battery/package/contents/ui/WidgetSurface.qml`, `extensions/media/package/contents/ui/WidgetSurface.qml`, `extensions/updater/package/contents/ui/WidgetSurface.qml`, `extensions/dock/src/backend/FluctusApplet.cpp`

How widgets report missing pieces, and how they keep working when Fluctus Glass isn't there.

## Reporting a problem

- Use a `Kirigami.InlineMessage` placed where it matters: the Liquid Glass notice sits with the glass settings and on presets that need it, not at the top of every page. Each applet has a `GlassEffectNotice.qml`.
- `Information` when something optional is missing (Fluctus Glass not installed); `Warning` when the user chose something that can't work right now.
- Every message offers the next step as actions: fix it directly when possible (turn on Fluctus Glass), otherwise copy a command, open a guide or Desktop Effects, and always *Check again*. The message disappears once the problem is gone.

## The fallback when Liquid Glass is missing

Liquid Glass needs the Fluctus Glass KWin effect and, for QML, the `Kogical.FluctusGlass` module. Without them every widget must still load and look right, using the pre-Liquid-Glass macOS look: dense, softly blurred Frosted glass with a crisp hairline.

- Never import `Kogical.FluctusGlass` from a file the widget needs to start. Only files loaded through a `Loader` import it (`PopupGlassArea.qml` in the dock, `GlassSurface.qml` and `GlassProfileSettings.qml` in battery, media and updater), and the `Loader` falls back to the Frosted surface when it fails.
- Options that need Liquid Glass stay listed. Either lock them as *(needs Fluctus Glass)*, as the dock does because its materials have no automatic fallback, or accept them and show the fallback with a `Warning` saying so, as Fluctus Battery and Fluctus Media do. Never let the user think they got Liquid Glass when they didn't.
- Preset cards that use Liquid Glass say what happens without it, and the preview shows the fallback the user will really get.
- C++ checks whether the effect is running with `fluctus::glass::GlassRequest::serviceRegistered()`.

## Sharing with other tools

- Don't fight tools that own the same surface: when Panel Colorizer styles the panel, the dock says so and leaves the panel background alone.
- Settings that belong to the system (KWin's blur strength) are labeled as shared and saved through the page's `saveConfig()`, not the widget's config.
- A panel with Adaptive or Opaque opacity draws itself and its applet popups solid, so no effect can show glass there; the dock's Appearance page offers *Make Translucent*.
