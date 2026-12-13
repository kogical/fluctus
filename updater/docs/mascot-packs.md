# Creating Fluctus Updater Mascot Packs

Specification and authoring guide for custom **Fluctus Updater** (`com.kogical.fluctus.updater`) mascot packs. Designed so either a human artist or an AI coding/design agent can produce a ready-to-import pack on the first try.

---

## 1. Packaging & Directory Layout

A mascot pack is either a **folder** or a **`.zip` archive** containing `pack.json` at the root or inside a single top-level directory:

```text
my-mascot.zip
└── my-mascot/                  # Optional single wrapper directory
    ├── pack.json               # Required manifest
    └── sprites/                # Relative paths only (subfolders optional)
        ├── updating.webp       # Animated WebP (8-bit alpha)
        ├── celebrating.webp
        ├── happy.svg           # Mix and match formats freely per state
        ├── curious.png
        ├── bored.gif
        ├── sad.png
        ├── dramatic.webp
        └── reboot.webp         # Optional dedicated reboot-waiting sprite
```

### Path & ID Rules
- Every sprite path in `pack.json` must be **relative to `pack.json`** (no leading `/` or `\` and no `..` traversal segments).
- `id` is sanitized to lowercase `[a-z0-9_-]` (spaces become `-`).
- Built-in IDs (`cat`, `edek`, `robot`, `minimal`) are reserved; importing a pack with a colliding ID automatically suffixes `-custom` to its installed ID.
- Installed user packs live in:
  ```text
  ~/.local/share/fluctus-updater/packs/<id>/
  ```
  (Overrideable for testing via `FLUCTUS_UPDATER_PACKS_DIR`.)

---

## 2. `pack.json` Schema

### Required Fields

| Key | Type | Notes |
| --- | --- | --- |
| `id` | `string` | Unique pack identifier (e.g. `"my-cat"`). Non-empty. |
| `name` | `string` | Display name shown in **Settings → Mascot**. Non-empty. |
| `sprites` | `object` | Map of state keys to relative image paths. Must include **at least one** existing file. |

### Optional Fields

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `author` | `string` | `""` | Creator credit shown next to `name`. |
| `version` | `string` | `"1.0"` | Free-form version string. |
| `description` | `string` | `""` | Short summary shown on the pack card. |
| `pixelArt` | `boolean` | `false` | `true` disables smoothing/mipmapping (nearest-neighbor scaling for pixel art). |
| `headlines` | `object` | `{}` | Optional headline overrides per state (string or array of strings). |
| `quips` | `object` | `{}` | Optional flavor messages per state (string or array of strings). |
| `colors` | `object` | `{}` | Optional `#RRGGBB` / Qt color overrides for status accents, bezel shimmer, and ripple. |
| `labels` | `object` | `{}` | Optional UI chrome & package-status label overrides. |

---

## 3. States, Triggers & Fallback Order

There are **7 moods** plus **1 dedicated `reboot` state**:

| State Key | When It Appears | Fallback If Sprite Omitted |
| --- | --- | --- |
| `updating` | `/var/lib/pacman/db.lck` is held (update actively running) | `celebrating` → `happy` → … |
| `celebrating` | Recently updated (within configured celebration window, 0 pending) | `happy` → `updating` → … |
| `happy` | Up to date (0 pending updates) | `celebrating` → `curious` → … |
| `curious` | Small batch of pending updates or a few days since last update | `happy` → `bored` → … |
| `bored` | Moderate batch or getting stale | `curious` → `sad` → … |
| `sad` | Large batch or neglected for many days | `dramatic` → `bored` → … |
| `dramatic` | Very old / huge backlog (circuit breaker) or critical CVE pending | `sad` → `bored` → … |
| `reboot` | 0 pending updates, not updating, and kernel/core libs need a reboot | Current mood (`celebrating` / `happy`) |

You can provide all 8 sprites for the richest experience, or start with as few as 2 (e.g. `happy` and `sad`) and let the fallback chain fill the rest.

---

## 4. `sprites`, `headlines`, `quips`, `colors`, and `labels`

### `sprites`
Maps any state key above to either a relative path string or an object with `"file"` (or `"path"` / `"src"`):
```json
"sprites": {
  "happy": "sprites/happy.webp",
  "sad": "sprites/sad.png",
  "curious": { "file": "sprites/curious.svg" },
  "reboot": "sprites/reboot.webp"
}
```

### `headlines`
- Each state key maps to a string or array of strings.
- **Dynamic default:** Omit states like `curious` / `bored` / `sad` if you want the widget to display its built-in dynamic count (`"5 updates waiting"`).
- **Animated `updating` headline:** Provide an array of frames to cycle every `450 ms` while updating, e.g.:
  ```json
  "updating": [
    "Munching updates.",
    "Munching updates..",
    "Munching updates..."
  ]
  ```

### `quips`
- Each state key maps to a string or array of strings (rotated across checks/updates).
- Keep quips concise (ideally **under ~70 characters**) so they wrap cleanly on compact desktop tiles and panel popups.

### `colors`
All keys are optional and accept standard hex colors (`"#RRGGBB"` or `"#AARRGGBB"`):
- Mood accents: `updating`, `celebrating`, `happy`, `curious`, `bored`, `sad`, `dramatic`
- Reboot accent: `reboot` (defaults to yellow/amber)
- Liquid Glass effect accents:
  - `shimmer` — rotating bezel light while updating
  - `ripple` — one-shot completion refraction ripple when an update finishes

### `labels`
All keys are optional:

| Key | Default | Notes |
| --- | --- | --- |
| `title` | `"Updates"` | Header title in the full widget. |
| `updateButton` | `"Update via %1"` | Primary CTA when updates are pending. `%1` is replaced with the configured updater app name (e.g. `paru`, `CachyOS PI`). |
| `rebootButton` | `"Restart System"` | Repurposed CTA when `reboot` is waiting (opens Plasma's abortable reboot confirmation screen). |
| `queued` | `"Queued"` | Live install badge for waiting packages. |
| `downloading` | `"Downloading"` | Live install badge while `.part` files download. |
| `installing` | `"Installing"` | Live install badge while ALPM unpacks/installs. |
| `installed` | `"Installed"` | Live install badge once a package finishes. |

---

## 5. Image Formats & Visual Craft Guidelines

### Supported Formats & Mix-and-Match
Every state can independently use any format supported by the host's Qt 6 `QImageReader` plugins:
- **Animated (looping):** `.webp` (animated WebP with full 8-bit alpha — **recommended**), `.gif`
- **Static (crisp HiDPI mipmapped):** `.svg`, `.png`, `.webp` (static), `.jpg`/`.jpeg`, `.avif`, `.jxl`, `.ico`

Fluctus Updater inspects each file with `QImageReader`:
- Multi-frame `.webp` / `.gif` automatically render via `AnimatedImage` (pauses when hidden = 0% idle CPU).
- Single-frame `.webp` / `.png` / `.svg` automatically render via `Image` with HiDPI `sourceSize` and mipmapping (unless `pixelArt: true`).
- If a pack includes a format the user's system lacks a Qt plugin for (or a missing file), **the pack still installs**, and **Settings → Mascot** alerts the user immediately on import (plus adds a warning badge on the pack card) naming the affected state(s).

### Visual Guidelines (Important for Liquid Glass!)
- **Always use a transparent background** (alpha channel) so the sprite floats cleanly on Liquid Glass and frosted surfaces.
- **Add a subtle dark outline or drop shadow** around light/pastel shapes (and keep mid-tone contrast) so the mascot reads clearly over both bright and dark wallpapers.
- **Framing & aspect ratio:**
  - Square icons/heads: `256×256` or `320×320` (1:1).
  - Full-body characters / wide poses (e.g. with a tail): `360×300` (6:5) or `384×320`, filling ~80–88% of the canvas so small widget sizes stay expressive. Users can tune **Mascot width** (`44–220 px`) and **Mascot height** (`44–180 px`) independently in **Settings → Appearance**.
- **Built-in widget motion:** When animations are enabled, `MascotView` adds a gentle bounce on `celebrating`/`updating` and an occasional tiny shiver on `dramatic` — leave ~6–8% vertical headroom so nothing clips.

### Recipe: Crisp Animated WebP from Parametric SVG Frames
For AI agents generating custom animated companions on Linux without external asset dependencies, rendering high-res SVG frames with `rsvg-convert` and assembling with `img2webp` produces small, razor-sharp, 8-bit-alpha looping animations:

```bash
# 1. Render 24 SVG frames (phase = 0 .. 2*pi*(23/24)) to transparent PNGs:
rsvg-convert -w 360 -h 300 -o frame_00.png frame_00.svg

# 2. Pack into a seamless looping animated WebP (e.g. 90 ms/frame ≈ 2.16 s loop):
img2webp -loop 0 -lossy -q 90 -m 4 \
  -d 90 frame_00.png -d 90 frame_01.png ... -d 90 frame_23.png \
  -o sprites/happy.webp

# 3. Verify frame count:
webpinfo sprites/happy.webp | grep -c "Chunk ANMF"
```

Use a periodic phase (`2π * i / N`) with phase lag along joints (e.g. tail base → mid → tip) so frame `N-1` loops seamlessly into frame `0` with no jump.

---

## 6. Complete Example `pack.json`

See the bundled Edek pack at [updater/packs/edek/pack.json](../packs/edek/pack.json) for a full production example, or copy this starter template:

```json
{
  "id": "example-pet",
  "name": "Example Pet",
  "author": "You",
  "version": "1.0",
  "description": "A custom companion with mixed static and animated sprites.",
  "pixelArt": false,
  "sprites": {
    "updating": "sprites/updating.webp",
    "celebrating": "sprites/celebrating.webp",
    "happy": "sprites/happy.webp",
    "curious": "sprites/curious.png",
    "bored": "sprites/bored.png",
    "sad": "sprites/sad.svg",
    "dramatic": "sprites/dramatic.gif",
    "reboot": "sprites/reboot.webp"
  },
  "headlines": {
    "updating": ["Updating.", "Updating..", "Updating..."],
    "celebrating": ["Freshly updated"],
    "reboot": ["Reboot waiting"]
  },
  "quips": {
    "updating": ["Installing fresh packages..."],
    "celebrating": ["All shiny and up to date!"],
    "happy": ["Cozy and current."],
    "curious": ["A few new updates arrived."],
    "bored": ["Still waiting on those updates..."],
    "sad": ["Packages are getting stale..."],
    "dramatic": ["Too many updates! Please run your updater!"],
    "reboot": ["Fresh updates are in — restart when ready."]
  },
  "colors": {
    "updating": "#7CC8F8",
    "celebrating": "#30D158",
    "happy": "#30D158",
    "curious": "#64D2FF",
    "bored": "#FFD60A",
    "sad": "#FF9F0A",
    "dramatic": "#FF453A",
    "reboot": "#FFD60A",
    "shimmer": "#64D2FF",
    "ripple": "#4CD964"
  },
  "labels": {
    "title": "Example Pet",
    "updateButton": "Update via %1",
    "rebootButton": "Restart System"
  }
}
```

---

## 7. Agent Verification Checklist

Before handing a generated pack to the user:
1. Validate `pack.json` parses cleanly (`python3 -m json.tool pack.json`).
2. Confirm every relative path in `sprites` exists on disk, uses no `..` or leading `/`, and decodes cleanly (for WebP animations, verify `webpinfo <file> | grep -c "Chunk ANMF"` > 1).
3. Render a contact sheet (e.g. `magick montage`) over a dark translucent backdrop and visually inspect framing, legibility, and transparency.
4. Package either into `~/.local/share/fluctus-updater/packs/<id>/` (then click **Settings → Mascot → Reload**) or as `<id>.zip` (import via **Settings → Mascot → From .zip…**).
5. Test all 7 moods, **Reboot Waiting**, **Live Package Install**, and **Replay Completion Ripple** in **Settings → Preview**.
