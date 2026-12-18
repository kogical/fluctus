# Editing the READMEs

Verified: 2026-12-18 · Covers: `README.md`, `dock/README.md`, `battery/README.md`, `updater/README.md`, `glass/README.md`, `libs/glassclient/README.md`, `libs/liquidglass/README.md`, `crates/liquidglass/README.md`, `crates/scintilla/README.md`, `crates/scintilla/HALL-OF-SHAME.md`

Rules for the user-facing `README.md` files at the root and in each component.

## Who reads them

- The root `README.md` is the GitHub landing page: someone on Plasma deciding whether to install Fluctus. It says what each piece does, how to install it, and where to go next.
- Component READMEs serve the person who already picked that piece: what it does, how to install and set it up, and the fixes for problems they will actually hit.
- Library and crate READMEs (`libs/*`, `crates/*`) serve developers embedding them: what it is, a short working example, where the full API lives. `crates/scintilla/README.md` must make sense on its own, outside Fluctus.

## Rules

- Load the `copywriting` skill (`.agents/skills/copywriting`) before changing wording. Pure link fixes don't need it.
- Keep the voice: plain, a little dry, confident. The updater's tagline and the Hall of Shame are allowed to be funny; the rest is not.
- No internals. Layer diagrams, invariants, math and test commands belong in `docs/`; a README links there in one line ("How it works: docs/…").
- Every claim must hold today. Resource numbers come from [glass/performance.md](../glass/performance.md) and say what was measured. No "coming soon" or roadmap lines; those are GitHub issues.
- Commands in a README must run as written from the folder the README says.
- Images live in `assets/branding/` (the brand kit, described in its `README.md`) or next to the component that owns them, never in `docs/`. The root README opens with `banners/fluctus-banner-links.svg`; component READMEs that show the mark use `logos/fluctus-mark-on-dark.svg` and `-on-light.svg` in a `<picture>` so it holds up on both GitHub themes. PNGs aren't committed: `just branding` renders them into `build/branding/`.
- Demo clips are looping animated WebPs in `<component>/assets/fluctus-<component>[-<what>]-demo.webp` (for example `dock/assets/fluctus-dock-ripple-demo.webp`): a few seconds that start and end at rest, cropped tight around the widget and its popups at native resolution with no scaling, under 2 MB. Fake data for a recording comes from the component's own demo recipe (`just battery demo`; `just dock demo` fills a launcher progress bar, and the hovered preview ripples when it ends), never from edited screenshots. The root README's `## Showcase` section, before Install, is a gallery of at most two clips per row, one `<p align="center">` per row. Within a row, percent widths add up to under 100% and give both clips the same height (row 1, the dock: `55.3%` and its ripple `38.8%`; row 2: battery `22.1%`, updater `30%`), so a row never wraps. Three `&nbsp;` separate two clips, and their labels get the same gap so they stay aligned. Under each clip, after a `<br>`, sits its label: `<component>/assets/fluctus-<component>-caption.svg` at the same percent width, linked to the component README. Each label's viewBox width is its clip's rendered width in GitHub's 838 px column (battery `185`, updater `251`; the dock row shares one caption across both clips and the gap, `96.5%` and `809`) and every label is 76 high: a name and two short lines, so the labels share one height and font size. No table: GitHub draws cell borders that can't be turned off. Each component README shows its own clip under the header, at full width for wide clips and at native width for small widgets (`width="352"` for the updater, `258` for the battery), so they don't get upscaled.
- No AI tells: no "it's not X, it's Y", no negation lists, no em dashes in headings or taglines, no exclamation marks.
