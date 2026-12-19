# Settings pages

Verified: 2026-12-17 · Covers: `extensions/dock/package/contents/config`, `extensions/dock/package/contents/ui/ConfigPresets.qml`, `extensions/dock/package/contents/ui/ConfigHint.qml`, `extensions/dock/package/contents/ui/ConfigSlider.qml`, `extensions/battery/package/contents/ui`, `extensions/media/package/contents/ui`, `extensions/updater/package/contents/ui`

How every Fluctus settings page is organized, worded and previewed. The dock's `Config*.qml` pages are the reference; when a page and this doc disagree, fix one of them.

## Principles

1. Show, don't describe: a page that changes how something looks carries a live preview that reacts before Apply.
2. Start from a good whole, then tune: the first page offers complete looks (presets); single knobs come after.
3. Plain words, real consequences: labels name the thing, control text says what happens, hints give numbers or what the user will see.
4. Only what applies: settings that don't apply to the current choice are hidden; settings whose parent toggle is off are disabled, so users see what turning it on would offer.
5. Never a dead end: when something is missing, the page says so where it matters and offers the fix ([glass-fallback.md](glass-fallback.md)).

## Organization

- Pages are `ConfigCategory` entries in `config/config.qml`, one short noun or noun pair plus a Breeze icon. Order: presets, how it looks, how it moves or sizes, how it behaves.
- Sections are `Kirigami.Separator { Kirigami.FormData.isSection: true }` with a Title Case label. Three to six per page; split the page beyond that.
- One idea per row: a label, one control, at most one hint. Related checkboxes share one label and stack.
- Layout is `KCM.SimpleKCM` with a `Kirigami.FormLayout`. Sliders and hints are capped at 22 grid units wide.
- A page that edits several ordered lists (Fluctus Media's Layout page) puts one tab per list in the page header, and each tab holds a drag-handle list (`Kirigami.ListItemDragHandle`) with a checkbox per item, presets and Reset; see `extensions/media/package/contents/ui/BlockEditor.qml`.

## Presets

- A grid of cards, each with a live preview rendered by the real widget component, a heading and one short sentence. The preset in use has a checkmark.
- Selecting a card does not save: the page sets `unsavedChanges`, a `Kirigami.InlineMessage` says what Apply will do, and `saveConfig()` writes the values.
- When presets cover independent aspects, checkboxes choose which parts to apply; disruptive parts (how things move) default to off.
- Editing a preset-controlled value by hand clears the active preset (`markCustom()`), so the checkmark never lies.

## Live previews

- The preview sits in the page `header`, with a short caption, a *Light wallpaper* switch and a separator below it.
- It binds to the page's controls, not saved config, and uses sample icons or devices on a sample wallpaper, never the user's live data.
- It uses the real components and materials, and shows the fallback when Fluctus Glass isn't running.

## Controls

| Use | For |
| --- | --- |
| `QQC2.CheckBox` | An optional behaviour |
| `QQC2.Switch` | Something that turns on or off immediately in the preview |
| `QQC2.ComboBox` | Three to six named, exclusive choices, with a hint that describes the current one |
| `ConfigSlider` | A continuous amount with a fixed-width read-out |
| `QQC2.SpinBox` | A small exact number with a unit |

- Read-outs use human units (`%1 px`, `%`, `×`) or words when numbers mean little.
- `ConfigHint.qml` and `ConfigSlider.qml` are shared building blocks; each applet keeps a copy in its package.

## Language

- Labels: sentence case, ending with a colon (*Corner roundness:*).
- Control text: the outcome, starting with a verb, no final period (*Hide the panel behind the dock*). Avoid *Enable*, *Disable*, *Toggle*.
- Hints: full sentences with real numbers where possible, and side effects outside the widget (*Blur strength is shared by every blurred surface on your desktop*).
- Name things as users see them (*Liquid Glass*, *Frosted*, *panel*, *receiver*); no config keys, D-Bus names or jargon in labels.
- No exclamation marks, no "please", no blame. US English, typographic quotes and ellipsis.

## Adding a setting or a QML file

1. Declare the `<entry>` with a sensible `<default>` in the applet's `package/contents/config/main.xml`.
2. Expose `cfg_<name>` on the right page and read it through `Plasmoid.configuration.<name>`.
3. Add any new QML file to the applet's QML source list in its `CMakeLists.txt` (`FLUCTUS_QML_SOURCES` in the dock, which sets each file's resource alias).
4. A visual setting shows in the live preview and the preset cards, and works without Fluctus Glass.
