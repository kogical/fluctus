# MPRIS client

Verified: 2026-12-19 · Covers: `libs/mpris`, `extensions/dock/src/backend/MprisTypes.hpp`, `extensions/media/src/backend/MprisTypes.hpp`

How `Fluctus::Mpris` finds media players on the session bus, matches them to tasks, and how to use it from an applet.

## Pieces

| Type | File | What |
| --- | --- | --- |
| `MprisModel` | `libs/mpris/src/MprisModel.cpp` | List model of every `org.mpris.MediaPlayer2.*` name; owns the players |
| `MprisPlayer` | `libs/mpris/src/MprisPlayer.cpp` | One player: properties, capabilities, async control calls |
| Matching helpers | `libs/mpris/src/MprisMatching.cpp` | Metadata parsing, launcher URL and bus name parsing, the parent-pid walk; no D-Bus |

Qt Core and Qt DBus only, so the library stays Apache-2.0 and usable outside Plasma.

## Behaviour worth knowing

- A player becomes a row only after both `GetAll` replies and its pid lookup finish, so a row never appears half-filled. Code that resolves a player on `rowsInserted` (the dock's `mprisRevision`) relies on this.
- `playerForLauncherUrl(url, pid)` tries, in order: the player's own pid, a player started by `pid` (walking `/proc/<pid>/stat` parents), then the launcher's desktop entry against the player's `DesktopEntry` or bus name. A bare desktop entry also matches the other side's last reverse-DNS part, so `firefox` matches `org.mozilla.firefox`; two dotted ids must match whole, or every `*.app` would match `org.kde.kdeconnect.app`.
- Flatpak players connect through `xdg-dbus-proxy`, so their pid is the proxy's; only the desktop-entry match finds them.
- Capabilities follow the spec: every `can*` except `canRaise` and `canQuit` is false while `CanControl` is false. `canStop` is `canControl`, since MPRIS has no `CanStop`.
- MPRIS never signals `Position` while playing. `position` is the last reported value; `currentPosition()` extrapolates it with the rate, and the player asks again after a track, status or rate change.
- `mpris:trackid` is an object path. `setPosition()` needs it and falls back to a relative `Seek` when the player sends none.

## Using it from an applet

Link `Fluctus::Mpris` and add a header like `extensions/dock/src/backend/MprisTypes.hpp` (or Fluctus Media's, which also registers its own `MediaSources`) to the applet's sources, which names the types in the applet's own QML module with `QML_FOREIGN`; [decisions.md](../overview/decisions.md) says why. The header's folder must be on the target's include path, because qmltyperegistrar includes it by file name.

## Tests

`test_mpris` (CTest label `dock`) checks the helpers headless, then runs `MprisModel` against a fake player that `FakeService` exports on its own bus connection. The fake lives in `libs/mpris/tests/FakeMprisPlayer.hpp`, which Fluctus Media's test includes too. CTest wraps it in `dbus-run-session` when that exists; with no session bus the bus test skips.
