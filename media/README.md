# Fluctus Media

**What's playing, as a card that fits whatever space you give it**

Fluctus Media shows the song, video or podcast that's playing in any app that speaks MPRIS: Spotify, Elisa, VLC, mpv, your browser and your phone through KDE Connect. One player gets a card with its cover; when several are playing, it switches to a list, and you can pin the one you care about. It replaces Plasma's Media Player widget in the panel and on the desktop. Requires KDE Plasma 6.8+.

## Looks

Pick one on the **Appearance** settings page:

| Look | What it does |
| --- | --- |
| **Liquid** | Glass that catches the light under your pointer, with a cover that tilts toward it |
| **Ambient** | The cover, blurred, fills the whole widget |
| **Minimal** | The cover and the text on plain glass |

By default the background, the progress bar and the play button take their colour from the cover; turn off **Tint with the cover's color** to use your accent colour instead.

## A card that fits

Make the widget tall and the cover sits on top. Make it wide and the cover moves to the left. A long, short strip becomes a bar with the title and the controls, and a small square keeps only the controls. When space runs out, the album, the times and the source go first and the cover stays as large as it can.

You choose what's on the card, in each list row and in the panel, and in what order, on the **Layout** page: drag the parts into place, hide the ones you don't want, or start from **Full**, **Compact** or **Text only**.

## Volume

Off by default. Turn on the volume part on the **Layout** page and it controls that app's own volume in Plasma's mixer, not the whole system. An app the mixer can't match falls back to its own volume setting. **Other apps making sound**, on the **General** page, adds a slider to the list for apps that play sound without being a media player, like games and calls.

## In the panel

The panel shows the cover, the title, play/pause and next. Middle-click plays or pauses; the scroll wheel changes the volume, or seeks if you prefer (**General** page). With nothing playing it hides itself, or shows a placeholder if you'd rather it kept its place. In Edit Mode it always shows, so you can still find it.

## Leaving apps out

The **Sources** page lists every app that has played something. Untick one to leave it out, or hide everything from KDE Connect or from web browsers in one go.

## Install

```bash
just media install
just media preview   # the installed widget in its own window
```

Then right-click your panel or desktop, choose **Add Widgets…** and add **Fluctus Media**. `just install` at the repository root installs it along with the rest of Fluctus.

## Without Fluctus Glass

Liquid Glass comes from [Fluctus Glass](../glass/README.md), a KWin effect. Without it, the widget still loads and uses **Frosted** glass; the settings say so and offer to install or turn on the effect.

## Developing

How the widget is built: [docs/media/architecture.md](../docs/media/architecture.md).

Licensed under [Apache-2.0](../LICENSE).
