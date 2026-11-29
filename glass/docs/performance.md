# Fluctus Glass: performance measurements

How much Liquid Glass costs compared to KWin's stock Blur, measured in a real session with
[`tools/bench/bench.py`](../tools/bench/bench.py) (`just glass bench`). Add new runs at the top.

## Method

`bench.py` switches only the `fluctusglass` effect. KWin's Blur effect stays loaded, so "off" means
plain blur where the glass would be. Each scenario runs for a fixed window and records:

- **CPU**: cumulative CPU time of `kwin_wayland` and `plasmashell` over the window, as % of one core.
- **GPU power**: mean NVIDIA board power from `nvidia-smi` (every 500 ms).
- **Memory**: PSS of plasmashell, RSS of kwin_wayland (its smaps are root-only), mean VRAM in use.

| Scenario | What happens |
|---|---|
| idle | nothing |
| drag | a throwaway mpv window sweeps behind the dock (moving backdrop) |
| video | an mpv test pattern animates on screen (see the notes per run for its placement) |
| pointer | the effect's debug hook replays a pointer path over the dock pill |

On/off order alternates every repetition to cancel drift. Results are medians, with min..max in
brackets. Ignore `nvidia-smi`'s GPU utilization column: the GPU's power-state clock changes make it
noisier than the differences being measured (it read *higher* with glass off). Board power is the
reliable GPU number.

## 2026-11-29: after the audit fixes

Same machine, setup and method as the baseline below (2 × 30 s per scenario), with the fixed effect
and dock installed. The video scenario now covers the whole output, so it plays *behind* the dock.
Raw data: [`tools/bench/results/2026-11-29-after-fixes/`](../tools/bench/results/2026-11-29-after-fixes/).

Compare the **on − off** columns, not absolute values between runs: this run's glass-off baseline
was noisier (idle kwin 1.9–3.0% against 0.5–0.6% in the baseline run).

| Scenario | kwin CPU on − off: before → after | GPU power on − off: before → after |
|---|---|---|
| idle | +1.1 → −0.8 (noise) | +0.2 → −0.8 W (noise) |
| drag behind dock | +4.8 → +4.2 | +2.0 → +0.4 W |
| video behind the dock | +2.6 → +3.2 | +0.5 → +0.7 W |
| pointer over the pill | +3.2 → +1.1 | +1.2 → −1.6 W (noise) |

### Reading

- Idle stays free. Pointer response got cheaper (+3.2 → +1.1 points of one core).
- Dragging a window behind the dock costs about the same CPU, but far less GPU power
  (+2.0 → +0.4 W): the capture and blur textures are no longer reallocated while the backdrop moves.
- Video behind the dock is unchanged within noise: there KWin repaints the dock area every frame
  anyway, and the glass must follow the video.
- No scenario here isolates the biggest structural fix (damage *far* from the glass, such as a
  blinking cursor in a maximized window, no longer repaints it), nor the dock-side savings during
  window drags (TasksModel geometry updates are now skipped). Plasmashell CPU in the drag scenario
  is 2.5–2.9% here against 3.6–4.7% in the baseline run, but that comparison crosses runs.
- With 2 runs per scenario, differences under about 1 point of CPU or 1 W are within noise.

## 2026-11-29: baseline before the audit fixes

- **Machine**: AMD Ryzen 7 7700, NVIDIA RTX 5060 Ti (driver 620.73.04, KWin on OpenGL ES),
  2 × 1920×1080 outputs, CachyOS kernel 7.3.6, KWin / Plasma 6.8.3.
- **Setup**: global mode; one glass shape on screen (the Fluctus Dock pill, about 290×54 px).
- **Runs**: 2 repetitions × 30 s per scenario (video behind the dock: a separate 2 × 30 s run).
- **Raw data**: [`tools/bench/results/2026-11-29/`](../tools/bench/results/2026-11-29/).

| Scenario | kwin CPU, off → on | plasmashell CPU, off → on | GPU power, off → on |
|---|---|---|---|
| idle | 0.6% → 1.6% (+1.1) | 0.4% → 0.4% | 13.5 → 13.7 W |
| drag behind dock | 4.5% → 9.3% (+4.8) | 3.9% → 4.2% | 15.8 → 17.8 W |
| video **next to** the dock (maximized, ends at the dock's strut) | 3.1% → 8.3% (+5.2) | 0.4% → 1.0% | 19.0 → 21.1 W |
| video **behind** the dock (covers the whole output) | 3.4% → 6.1% (+2.6) | 0.4% → 0.4% | 19.6 → 20.1 W |
| pointer over the pill | 0.9% → 4.1% (+3.2) | 0.4% → 0.4% | 13.8 → 15.0 W |

Memory did not move beyond noise (kwin ±1 MB, plasmashell ±8 MB, VRAM +6..35 MB).

### Reading

- At rest glass is nearly free: about 1% of one core in KWin and no measurable power.
- Anything moving under or near the glass roughly doubles KWin's CPU (+3–5% of one core) and adds
  up to 2 W of GPU power. Each change in the area the refraction samples redraws the whole effect:
  backdrop copy, blur chain and glass pass.
- Video *next to* the dock costs twice as much as video *behind* it. Behind the dock, KWin repaints
  that area anyway. Next to it, the video sits in the margin the refraction samples beyond the
  dock's window, so the effect repaints the dock glass on every video frame. That part is needed
  (the refraction must show the moving video). What was wasted: the effect repainted on *any* damage
  of a window overlapping that margin, wherever in the window it was. It now checks the frame's real
  repaint region instead.
- The pointer response costs about 3% of one core while the pointer moves over glass.
