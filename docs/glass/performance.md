# Glass performance

Verified: 2026-12-17 · Covers: `extensions/glass/tools/bench`

How the cost of Fluctus Glass is measured, and the reference numbers the READMEs quote.

## Method

- `just glass bench` runs `extensions/glass/tools/bench/bench.py` in your own session (about 20 minutes). It switches only the `fluctusglass` effect; KWin's Blur stays loaded, so "off" means stock blur in the same place.
- Scenarios: `idle` (the script does nothing), `drag` (a throwaway mpv window sweeps behind the dock), `video` (an mpv test pattern behind the dock) and `pointer` (the effect's `debug` hook replays a pointer path over the dock pill).
- It records CPU time of `kwin_wayland` and `plasmashell` as a share of one core, mean NVIDIA board power from `nvidia-smi`, plasmashell PSS, kwin RSS and VRAM.
- On/off order alternates every repetition; results are medians. Use board power for the GPU: `nvidia-smi`'s utilization column is noisier than the differences being measured.
- The bench measures the effect KWin loaded at login. Log out and in after `just glass update`, or you are measuring the old build.
- To see why the glass repaints, use the `debug fluctusglass stats` call in [effect.md](effect.md).
- Raw results are kept in `scripts/ts/src/glass/bench/results/<date>/`.

## Reference run: 2026-11-30

Ryzen 7 7700, RTX 5060 Ti (driver 620.73.04, KWin on OpenGL ES), 2 × 1920×1080, KWin / Plasma 6.8.3, global mode, the Fluctus Dock pill as the only glass. 3 repetitions × 40 s per scenario, nobody using the desktop. Raw data in `scripts/ts/src/glass/bench/results/2026-11-30/`.

| Scenario | kwin CPU, off → on | plasmashell CPU | GPU power, off → on |
| --- | --- | --- | --- |
| idle | 0.4% → 3.0% (+2.6) | unchanged | 12.7 → 13.2 W (+0.5) |
| drag behind the dock | 4.2% → 9.3% (+5.1) | unchanged | 15.5 → 17.4 W (+1.9) |
| video behind the dock | 3.5% → 9.2% (+5.7) | unchanged | 19.1 → 21.8 W (+2.8) |
| pointer over the pill | 0.7% → 5.6% (+4.9) | unchanged | 12.6 → 15.0 W (+2.4) |

Memory moved within noise (kwin −3..+2 MB, plasmashell −5..+2 MB, VRAM +2..+6 MB). Differences under about 0.5 points of CPU or 0.5 W are noise.

## Reading it

- The idle row is "an animating window touching the dock": a maximized window ending at the dock's top edge animated a progress indicator through the run. Refraction samples beyond the pill, into that window, so each of its frames redrew the glass (about 22 redraws a second, nearly all `margin`). With nothing changing next to the dock the glass isn't redrawn at all. Stock blur never looks outside its own window, so the off column pays nothing for this.
- This run was taken on a quiet desktop, so it is the upper end. On a busy desktop KWin is repainting anyway and the GPU is already clocked up, which hides part of the cost.
- The build measured was from before the shader-pipeline rewrite, which kept the same optics; re-run after a re-login to measure the current one.
