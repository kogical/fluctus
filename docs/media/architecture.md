# Media widget architecture

Verified: 2026-12-19 · Covers: `extensions/media/src`, `extensions/media/package`, `extensions/media/CMakeLists.txt`, `extensions/media/tests`

How Fluctus Media turns MPRIS players into a card, a list or a panel strip, and where its layout, colour and volume come from.

## Layers

| Layer | Path | What it holds |
| --- | --- | --- |
| Core | `extensions/media/src/core/MediaLogic` | Headless logic: which source is best, card or list (`viewKind`), source keys and kinds, block lists and presets, `fitCard`, `dominantColor`. Tested by `test_media_core`. |
| Model | `extensions/media/src/backend/MediaSources` | A list model over `Fluctus::Mpris`'s `MprisModel` with exclusions, pinning and a best source. Built as `fluctus_media_model` so the test can link it without Plasma. |
| Backend | `extensions/media/src/backend/` | `MediaApplet` (the `Plasma::Applet`: glass state, invokables over the core), `AudioStreams` (per-app volume), `CoverPalette` (cover colour), `MprisTypes.hpp` (QML_FOREIGN registration for types built outside the applet). |
| QML | `extensions/media/package/contents/ui/` | `main.qml`, `FullView.qml` (desktop and popup), `CompactView.qml` (panel strip), the card, list and settings pages. |

## Choosing what to show

- `MediaSources` keys each player by its lower-cased desktop entry, or its bus name, so one app with two instances counts once in the exclusion list. Keys the widget has seen go into `knownSources` so the Sources page can list apps that aren't running.
- With `pausedTimeout` set, a source that stopped playing leaves once the time is up (a pinned one stays), so the widget can fall back to "Nothing playing". A timer re-checks a few times per timeout.
- A player that is stopped with no track (a browser with no media tab) is left out until a track arrives.
- Plasma Browser Integration mirrors a browser tab the browser also exports itself; while it is there, the browser's own player with the same key is hidden.
- The best source is the pinned one, else the one that started playing last, else the one active last. Clicking a chip or a row pins it; clicking it again unpins it.
- Mode Auto shows a card while only one source plays or only one exists, and the list otherwise; Best always shows a card; List always shows the list.
- Row changes are applied as removes, moves and inserts, never a model reset, so the list's move transitions run and delegates keep their state.

## Blocks and fitting

- The card, list row and panel strip each draw an ordered list of blocks the user can hide and reorder (`cardBlocks`, `rowBlocks`, `stripBlocks`, stored as `id,-hiddenId,…`). `parseBlocks` drops unknown and duplicate ids and appends missing ones hidden, so old configs keep working when a block is added.
- `MediaCard.qml` measures each visible block's height through a `Repeater`, then `fitCard()` picks a shape: column (cover on top), side (cover left), bar (wide and short) or tiny (controls only). It drops optional blocks in a fixed order until the cover reaches its minimum, and Auto scores column against side by cover size minus a cost per dropped block. Blocks never depend on the card's width, so measuring can't feed back into the fit.
- The Layout page (`ConfigLayout.qml`, `BlockEditor.qml`) follows [ui/settings-pages.md](../ui/settings-pages.md): the card-or-list choice and Card, List and Panel tabs in a slim header; each tab scrolls through a live preview, its own options and its drag-handle block list.
- Previews (`MediaPreview.qml`, on Presets, Appearance and Layout) draw the real `MediaCard` and `SourceList` with sample players: `QtObject`s shaped like `MprisPlayer`, with SVG covers. That's why the card and list take their blocks, layout and rows as properties that default to the live config.

## Colour and looks

- `CoverPalette` reads the cover from a file, a `data:` URL or http(s) (8 MB cap, 10 s timeout), samples it at 24×24 and asks `dominantColor()` for the strongest saturated hue, falling back to the average. Results are cached per URL; while a new cover downloads the old colour stays, so the tint doesn't flash.
- The look (Liquid, Ambient, Minimal) only changes `LookBackdrop.qml` and a few details; the surface under it is `WidgetSurface.qml`, the same as Fluctus Battery, with the same fallback to Frosted when Fluctus Glass is missing ([ui/glass-fallback.md](../ui/glass-fallback.md)).

## Volume

- `AudioStreams` talks to PulseAudio (or PipeWire's Pulse server) through KF6PulseAudioQt, and only while some setting needs it: a volume block, *Other apps making sound*, or the panel wheel set to volume.
- *Other apps making sound* lists an app only after it has played for 3 s (`kOtherAppDelay`), so pings don't flash a row in. Event sounds (`media.role=event`) are skipped outright.
- Sink inputs are grouped per app and matched to a player by pid, then by a descendant pid (browsers play from a child process), then by binary or app name. With no match the volume block falls back to the player's MPRIS volume.

## Panel

- `CompactView.qml` draws the strip blocks in a horizontal panel and only the cover in a vertical or short one. Middle-click plays or pauses; the wheel changes volume, seeks, or does nothing (`panelWheel`).
- Scrolling to change the volume shows Plasma's own per-player volume popup (`osdService.mediaPlayerVolumeChanged` over D-Bus, `MediaApplet::showVolumeOsd`).
- With nothing playing it hides (`panelEmpty`) or shows a placeholder, and it always shows in Edit Mode so it can still be found.

## Tests

`test_media_core` (CTest label `media`) checks the core, then runs `MediaSources` against fake bus players from `libs/mpris/tests/FakeMprisPlayer.hpp`, inside `dbus-run-session`.

## Commands

`just media build`, `test`, `test-san`, `install`, `update`, `preview` (the installed widget in `plasmawindowed`).
