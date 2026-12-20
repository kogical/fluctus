# Fluctus docs

Verified: 2026-12-17

Start here. Each file is short and covers one topic; the code is the full reference. Before editing anything in `docs/`, read [WRITING.md](WRITING.md). Open work lives in GitHub issues, not here. The user-facing guides are the `README.md` files at the root and in each component.

## Where to look

| I want to… | Read |
| --- | --- |
| Understand how the monorepo fits together, and its licenses | [overview/architecture.md](overview/architecture.md) |
| Know why something is done this way, or what was ruled out | [overview/decisions.md](overview/decisions.md) |
| Set up a machine, build, test, install over a running session | [dev/setup.md](dev/setup.md) |
| Understand CMake, Cargo, the justfiles and CI, or add a component | [dev/build-system.md](dev/build-system.md) |
| Write or change a script behind a recipe (TypeScript, Bun) | [dev/scripts.md](dev/scripts.md) |
| Understand versions and update channels, cut a release, or record a tested Plasma | [dev/releases.md](dev/releases.md) |
| Follow the C++, QML and Rust rules, regenerate headers or GLSL | [dev/coding-standards.md](dev/coding-standards.md) |
| Edit a user-facing `README.md` | [dev/readme.md](dev/readme.md) |
| Build or change a settings page, add a config key or QML file | [ui/settings-pages.md](ui/settings-pages.md) |
| Handle a missing Fluctus Glass or another missing piece | [ui/glass-fallback.md](ui/glass-fallback.md) |
| Touch the dock's layout, delegates or animation loop | [dock/architecture.md](dock/architecture.md) |
| Change magnification, springs or bounce | [dock/physics.md](dock/physics.md) |
| Deal with panel blur, headroom, shortcuts or minimize geometry | [dock/plasma-panel.md](dock/plasma-panel.md) |
| Change the KWin effect, global mode or the glass D-Bus protocol | [glass/effect.md](glass/effect.md) |
| Work on Fluctus Particles (Snow engine, KWin stub, Desktop Effects KCM) | [particles/architecture.md](particles/architecture.md) |
| Change how glass looks | [glass/optics.md](glass/optics.md) |
| Compare against Apple's Liquid Glass | [glass/apple-reference.md](glass/apple-reference.md) |
| Measure or quote what glass costs | [glass/performance.md](glass/performance.md) |
| Work on the Rust renderer or the Qt Quick material | [liquidglass/engine.md](liquidglass/engine.md) |
| Read or control media players (MPRIS) | [mpris/client.md](mpris/client.md) |
| Work on the battery widget | [battery/architecture.md](battery/architecture.md) |
| Work on the media widget | [media/architecture.md](media/architecture.md) |
| Change discovery, correlation or watches in scintilla | [scintilla/architecture.md](scintilla/architecture.md) |
| Add or fix a vendor battery driver | [scintilla/vendors.md](scintilla/vendors.md) |
| Sort out hidraw permissions and udev rules | [scintilla/permissions.md](scintilla/permissions.md) |
| Work on the update checker or the mascot's mood | [updater/architecture.md](updater/architecture.md) |
| Make a mascot pack | [updater/mascot-packs.md](updater/mascot-packs.md) |

## All files

- [WRITING.md](WRITING.md): rules for writing and keeping these docs
- overview/: [architecture.md](overview/architecture.md), [decisions.md](overview/decisions.md)
- dev/: [setup.md](dev/setup.md), [build-system.md](dev/build-system.md), [scripts.md](dev/scripts.md), [releases.md](dev/releases.md), [coding-standards.md](dev/coding-standards.md), [readme.md](dev/readme.md)
- ui/: [settings-pages.md](ui/settings-pages.md), [glass-fallback.md](ui/glass-fallback.md)
- dock/: [architecture.md](dock/architecture.md), [physics.md](dock/physics.md), [plasma-panel.md](dock/plasma-panel.md)
- glass/: [effect.md](glass/effect.md), [optics.md](glass/optics.md), [apple-reference.md](glass/apple-reference.md), [performance.md](glass/performance.md)
- particles/: [architecture.md](particles/architecture.md)
- liquidglass/: [engine.md](liquidglass/engine.md)
- mpris/: [client.md](mpris/client.md)
- battery/: [architecture.md](battery/architecture.md)
- media/: [architecture.md](media/architecture.md)
- scintilla/: [architecture.md](scintilla/architecture.md), [vendors.md](scintilla/vendors.md), [permissions.md](scintilla/permissions.md)
- updater/: [architecture.md](updater/architecture.md), [mascot-packs.md](updater/mascot-packs.md)
