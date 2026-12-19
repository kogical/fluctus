# Mascot packs

Verified: 2026-12-17 · Covers: `extensions/updater/src/core/MascotPack.cpp`, `extensions/updater/src/core/MascotPack.hpp`, `extensions/updater/src/backend/PackManager.cpp`, `extensions/updater/package/contents/ui/MascotView.qml`, `extensions/updater/packs`

The format of a Fluctus Updater mascot pack, so a person or an agent can make one that imports on the first try. `extensions/updater/packs/edek/pack.json` is a complete real example.

## Layout

- A pack is a folder or a `.zip` with `pack.json` at its root or inside one top-level folder, and sprites at paths relative to `pack.json` (no leading `/` and no `..`).
- `id` is cleaned to lowercase `[a-z0-9_-]`, spaces becoming `-`. The built-in ids (`cat`, `edek`, `robot`, `minimal`) are reserved: an import that collides is installed as `<id>-custom`.
- Imported packs live in `~/.local/share/fluctus-updater/packs/<id>/` (`FLUCTUS_UPDATER_PACKS_DIR` overrides it). Users import from Settings → Mascot, which also has *Reload*.

## pack.json

| Key | Required | Notes |
| --- | --- | --- |
| `id`, `name` | yes | Non-empty strings |
| `sprites` | yes | State → path, or an object with `file` (also `path`, `src`). At least one file must exist. |
| `author`, `version`, `description` | no | Shown on the pack card; `version` defaults to `1.0` |
| `pixelArt` | no | `true` turns off smoothing and mipmaps |
| `headlines`, `quips` | no | State → string or array of strings, rotated between checks |
| `colors` | no | State accents plus `shimmer` (bezel light while updating) and `ripple` (completion ripple), as `#RRGGBB` or `#AARRGGBB` |
| `labels` | no | `title`, `updateButton` (`%1` is the updater app's name), `rebootButton`, `queued`, `downloading`, `installing`, `installed` |

## States

| State | When |
| --- | --- |
| `updating` | pacman holds its database lock |
| `celebrating` | Just updated, nothing pending |
| `happy` | Nothing pending |
| `curious` | A small batch, or a few days since the last update |
| `bored` | A moderate batch, or getting stale |
| `sad` | A large batch, or many days without updating |
| `dramatic` | A huge backlog (circuit breaker) or a critical CVE pending |
| `reboot` | Nothing pending, but the kernel or core libraries need a reboot |

- A missing mood sprite falls back to the nearest mood in `fallbackOrderFor()` (`MascotPack.cpp`); a missing `reboot` uses the current mood. Two sprites (`happy` and `sad`) are enough to start.
- Omit `headlines` for `curious`, `bored` or `sad` to keep the built-in count ("5 updates waiting"). An array for `updating` cycles as animation frames while updating.
- Keep quips under about 70 characters so they wrap well on small tiles.

## Images

- Any format the system's Qt image plugins read. Multi-frame WebP and GIF play as animations (paused while hidden); single frames render with HiDPI `sourceSize` and mipmaps.
- A file that is missing or can't be decoded doesn't block the import: Settings → Mascot names the affected states and marks the pack card.
- Use a transparent background and a subtle dark outline or shadow, so the sprite reads over bright and dark wallpapers on glass.
- Square heads: 256×256 or 320×320. Full bodies: around 360×300, filling 80–88% of the canvas. `MascotView` bounces on `celebrating` and `updating` and shivers on `dramatic`, so leave 6–8% vertical headroom.

## Animated WebP from SVG frames

Render frames with a periodic phase (`2π · i / N`, with phase lag along joints so the last frame loops into the first), then assemble them:

```bash
rsvg-convert -w 360 -h 300 -o frame_00.png frame_00.svg   # once per frame
img2webp -loop 0 -lossy -q 90 -m 4 -d 90 frame_00.png -d 90 frame_01.png … -o sprites/happy.webp
webpinfo sprites/happy.webp | grep -c "Chunk ANMF"          # frame count
```

## Before handing a pack over

1. `python3 -m json.tool pack.json` parses it.
2. Every sprite path exists, is relative and decodes; animated WebPs report more than one `ANMF` chunk.
3. A contact sheet (`magick montage`) over a dark translucent backdrop looks right.
4. Install it into the packs folder and *Reload*, or zip it and import it.
5. On Settings → Preview, check every mood, *Reboot waiting*, *Live package install* and *Replay completion ripple*.
