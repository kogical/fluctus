# Fluctus Updater

*Weaponizing human compassion to keep your system up to date.*

A compiled KDE Plasma 6 applet (`com.kogical.fluctus.updater`) for Arch Linux that tracks `pacman`, `paru` (AUR), and `flatpak` updates with zero root privileges, matches pending packages against the Arch Security Tracker, and reflects your update hygiene through an expressive mascot companion.

## Highlights

- **Event-driven, 0% idle CPU:** Watches `/var/lib/pacman/db.lck` and `/var/log/pacman.log` via Linux `inotify` (`QFileSystemWatcher`) and Flatpak updates via `systemd-journald` (`sd_journal_get_fd()` + `QSocketNotifier`).
- **High-signal filtering:** Hides dependency libraries and `pkgrel`-only rebuilds, collapses `plasma-*` / `kf6-*` / `qt6-*` families, and automatically promotes *any* library with a verified CVE fix from `security.archlinux.org`.
- **Importable mascot packs:** Ships with **Neko** (cat), **Edek** (animated sleepy tuxedo cat), **Bit** (robot), and **Minimal**. Import custom `.zip` or folder packs (`pack.json` mapping each state to any mix of SVG, PNG, GIF, or static/animated WebP sprites, plus optional custom headlines, quips, colors, and labels) directly from the widget settings.
- **Procrastination circuit breaker:** Trips automatically when your backlog gets absurdly huge.

## Custom Mascot Pack Format

See [docs/mascot-packs.md](docs/mascot-packs.md) for the complete schema, state fallback rules, format/animation behavior, color/label overrides, and animated WebP authoring guide (ready for both humans and AI agents).

```text
my-mascot/
├── pack.json
└── sprites/
    ├── happy.webp        # Mix and match SVG, PNG, GIF, or static/animated WebP
    └── sad.png           # Missing moods fall back gracefully!
```

```json
{
  "id": "my-mascot",
  "name": "My Mascot",
  "author": "You",
  "version": "1.0",
  "description": "Custom companion pack",
  "pixelArt": true,
  "sprites": {
    "updating": "sprites/updating.webp",
    "celebrating": "sprites/celebrating.webp",
    "happy": "sprites/happy.webp",
    "curious": "sprites/curious.webp",
    "bored": "sprites/bored.webp",
    "sad": "sprites/sad.webp",
    "dramatic": "sprites/dramatic.webp"
  },
  "quips": {
    "happy": ["All clean!"],
    "sad": ["Please run paru..."]
  }
}
```

## Development & Live Testing

```bash
just updater test       # Pure C++ core + real inotify + KZip pack import tests
just updater test-san   # ASan + UBSan
just updater update     # Build, install, and restart plasmashell
just updater preview    # Open in plasmawindowed
```

For interactive testing on an already up-to-date machine, override paths or commands via env vars:

```bash
FLUCTUS_UPDATER_CHECKUPDATES_CMD="printf 'linux 6.12.1-1 -> 6.13.0-1\nfirefox 134.0-1 -> 135.0-1\n'" \
FLUCTUS_UPDATER_SECURITY_URL="disabled" \
plasmawindowed com.kogical.fluctus.updater
```
