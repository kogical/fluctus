# Fluctus brand kit

Fluctus is a family of extensions for KDE Plasma, published under Kogical: a dock, a battery widget, an update widget and a KWin glass effect. The mark is called Four. It is a large diamond split into four smaller ones, one per extension: Updater on top, Battery on the right, Dock at the bottom and Glass on the left. The three widgets are solid Breeze colours. Glass is a pane of teal glass, and the 45° lines behind it bend to a shallower angle and fringe into rose and azure where they pass through it. That bend is the one piece of refraction in the kit, and it's what makes the mark Fluctus rather than four coloured tiles.

## Logo
- `logos/fluctus-logotype-on-dark.svg`: main logotype, the mark plus "Fluctus" in Fraunces Semibold (opsz 72). The caps are centred on the mark.
- `logos/fluctus-logotype-on-light.svg`: logotype for light backgrounds. The wordmark turns ink and the glass rim turns glass-deep so it holds up on white.
- `logos/fluctus-mark-on-dark.svg` / `-on-light.svg`: the four diamonds alone, on a transparent background. Only the glass rim changes between them.
- `logos/fluctus-app-icon-square.svg` / `-rounded.svg` / `-squircle.svg`: the mark on a slate field with faint 45° lines and a Breeze long shadow. Rounded uses the Kogical corner radius (111 on 512); squircle is a true superellipse (n = 5).
- `logos/fluctus-mark-small-48.svg` / `-32.svg` / `-22.svg` / `-16.svg`: pixel-grid art for 48 px and below. Every edge sits on a whole pixel, the glass is flat pale aqua, and the bent lines drop to two at 32 px, one at 22 px and a single highlight edge at 16 px. Use the file that matches the size; don't scale one to another.
- `logos/favicon.ico`: 16, 32 and 48 px, built from the small marks.
- Raster exports (PNG marks, icons and logotypes) are not committed; render them from the SVGs at the size you need.
- All text is outlined paths, so no font is needed to render anything. To change a word, outline it from the same fonts at the same size and baseline: the wordmark is Fraunces 600 (opsz 72) at 112 px in the links banner, 124 px in the clean banner, 120 px in the social card and 122 px in the logotype; taglines are JetBrains Mono 500 at 22 px; links are JetBrains Mono 400 at 17 px.

## Banners
1280×400, flat vector on Breeze slate: the Four mark large on the left, over a field of faint 45° lines that fades out towards the text. Inside the glass diamond the lines change angle and split into rose and azure, as they would through a real slab of glass.
- `banners/fluctus-banner-links.svg`: tagline plus GitHub and kogical.com links. For the README and the website.
- `banners/fluctus-banner-clean.svg`: wordmark only, no tagline or links.
- Raster exports are not committed; render them from the SVGs at the size you need.

## Social preview
- `social/fluctus-social-preview.svg`: GitHub's social preview card (Settings → General → Social preview), 1280×640. It shows the same scene with the wordmark, tagline and links.

## Typography (Google Fonts, SIL OFL)
| Role | Family | Weights | Used for |
|---|---|---|---|
| Display | Fraunces (opsz 72, SOFT 0, WONK 0) | 600 | wordmark, headings |
| Body | IBM Plex Sans | 400, 500 | body text |
| Mono | JetBrains Mono | 400, 500 | taglines, links, meta lines |

These are the same families as the Kogical, Charon, Styx and Kogical Skills kits.

## Colors
oklab is the source of truth; hex is the sRGB equivalent. The four extension colours are Breeze's own orange, green, blue and teal, so Fluctus sits naturally next to KDE's icons. Slate comes from Breeze Dark. That keeps this kit apart from Kogical's cobalt, the violet and gold of Charon and Styx, and the brick and amber of Kogical Skills.

| Token | Hex | Role |
|---|---|---|
| slate-deep | `#17191c` | banner background (bottom right) |
| slate | `#232629` | background, icon field bottom, wordmark on light |
| slate-raised | `#31363b` | raised panels |
| slate-hi | `#3b4146` | icon field top, highlights on slate |
| cloud | `#f4f6f7` | wordmark on dark |
| ink | `#232629` | wordmark on light |
| ink-soft | `#a1a9b1` | links and meta text on dark |
| mint | `#7fe6da` | mono taglines |
| updater | `#f67400` | Fluctus Updater diamond (top) |
| battery | `#27ae60` | Fluctus Battery diamond (right) |
| dock | `#1d99f3` | Fluctus Dock diamond (bottom) |
| glass | `#1abc9c` | Fluctus Glass diamond (left), glass tint |
| glass-light | `#7ff3e6` | glass gradient top |
| glass-deep | `#138f8a` | glass gradient bottom, glass rim on light |
| glass-pale | `#a8f4eb` | the glass diamond in the small marks |
| glass-shade | `#0d3b40` | shade inside the glass |
| fringe-rose | `#ff7ab8` | colour fringe, left edge of glass |
| fringe-azure | `#6aa8ff` | colour fringe, right edge of glass |

Full values are in `tokens/fluctus.css` and `tokens/fluctus.json`.

## Rules of thumb
- Each diamond belongs to one extension and keeps its place: Updater top, Battery right, Dock bottom, Glass left. If an extension is added, it gets a colour in the tokens, not a fifth diamond in the mark.
- Only Glass is glass. The other three diamonds are flat, solid colour with no outlines, sheen or texture.
- Refraction happens inside the glass and nowhere else: lines bend at its edge, never outside it. Rose and azure are only ever the fringe on glass.
- Light comes from the top left, and the long shadow falls at 45° to the bottom right, as in Breeze.
- No KDE gear, no Plasma logo, and no Apple Liquid Glass imagery. The tagline is the only place KDE is named.
- For anything 48 px or smaller, use the `mark-small` file for that size.
- Taglines say what Fluctus is, in plain words. No middle-dot separators, and go easy on em dashes.
