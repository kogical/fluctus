# Fluctus Updater

*Weaponizing human compassion to keep your system up to date.*

<p align="center">
  <img src="assets/fluctus-updater-demo.webp" alt="Fluctus Updater installing three pacman updates while Edek the cat munches through them, then goes to sleep" width="680">
</p>

A Plasma 6.8+ widget for Arch Linux that watches `pacman`, `paru` (AUR) and Flatpak updates without root, checks pending packages against the Arch Security Tracker, and shows how you're doing through a mascot whose mood follows your backlog.

## Highlights

- **Quiet until something happens.** It reacts to pacman's lock file and log and to Flatpak's journal entries instead of polling, and checks for new updates on a timer you set.
- **Only what matters.** Dependency libraries and rebuild-only bumps stay hidden, `plasma-*`, `kf6-*` and `qt6-*` collapse into one line each, and any package with a known security fix moves to the top.
- **Reboot reminders.** After a kernel or core library update, the mascot waits for a restart and the button offers one.
- **Mascots.** Neko (a cat), Edek (an animated sleepy tuxedo cat), Bit (a robot) and Minimal come built in. Import your own from a folder or a `.zip` in the widget's settings.
- **A circuit breaker.** Let the backlog get absurd, and the mascot gets dramatic.

## Install

```bash
just updater install
just updater preview   # the installed widget in its own window
```

Then right-click your panel, choose **Add Widgets…** and add **Fluctus Updater**. `just install` at the repository root installs it along with the rest of Fluctus.

## Make your own mascot

A pack is a `pack.json` and a folder of sprites in any mix of SVG, PNG, GIF and static or animated WebP. Missing moods fall back to the nearest one, so two sprites are enough to start:

```text
my-mascot/
├── pack.json
└── sprites/
    ├── happy.webp
    └── sad.png
```

```json
{
  "id": "my-mascot",
  "name": "My Mascot",
  "author": "You",
  "sprites": {
    "happy": "sprites/happy.webp",
    "sad": "sprites/sad.png"
  },
  "quips": {
    "happy": ["All clean."],
    "sad": ["Please run paru..."]
  }
}
```

The full format (every mood, headlines, colours, labels, image tips and a recipe for animated WebP) is in [docs/updater/mascot-packs.md](../../docs/updater/mascot-packs.md).

## Developing

How the checker and the moods work, and how to fake updates on an up-to-date machine: [docs/updater/architecture.md](../../docs/updater/architecture.md).

Licensed under [Apache-2.0](../../LICENSE).
