#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: GPL-3.0-or-later
"""A/B resource benchmark for Fluctus Glass in the running session.

Toggles only the `fluctusglass` KWin effect (stock Blur stays loaded, so "off" means plain blur
where glass would be), runs scripted scenarios, and records:

  * CPU time of kwin_wayland and plasmashell (cumulative /proc ticks over the window, not samples)
  * memory: PSS where readable, else RSS (kwin_wayland's smaps are root-only)
  * NVIDIA GPU utilization, board power and VRAM (nvidia-smi, if present)

Scenarios (each runs --seconds):
  idle     nothing happens
  drag     a throwaway mpv window sweeps behind the dock (moving backdrop)
  video    an mpv test pattern covering the whole output animates behind the dock
  pointer  the effect's debug hook replays a pointer path over the dock pill

Configurations alternate order every repetition to cancel drift. The effect is always reloaded at
the end, even on error or Ctrl+C. Only windows this script opens are touched.

Usage:  just glass bench            (or: python3 glass/tools/bench/bench.py --reps 3 --seconds 40)
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import signal
import statistics
import subprocess
import sys
import tempfile
import time
import uuid
from pathlib import Path

HERE = Path(__file__).resolve().parents[4] / "scripts/ts/src/glass/bench"
HZ = os.sysconf("SC_CLK_TCK")
SCENARIOS = ("idle", "drag", "video", "pointer")
METRICS = (
    ("kwin_cpu_pct", "kwin CPU %"),
    ("shell_cpu_pct", "plasmashell CPU %"),
    ("gpu_util_pct", "GPU util %"),
    ("gpu_power_w", "GPU power W"),
    ("vram_mb", "VRAM MB"),
    ("kwin_mem_mb", "kwin mem MB"),
    ("shell_mem_mb", "plasmashell mem MB"),
)


def kwin(*args: str) -> str:
    return subprocess.run(["qdbus6", "org.kde.KWin", *args], capture_output=True, text=True).stdout.strip()


def pid_of(name: str) -> int:
    out = subprocess.run(["pgrep", "-x", name], capture_output=True, text=True).stdout.split()
    if not out:
        sys.exit(f"{name} is not running")
    return int(out[0])


def cpu_ticks(pid: int) -> int:
    fields = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
    return int(fields[11]) + int(fields[12])  # utime + stime


def mem_mb(pid: int) -> float:
    for path, key in ((f"/proc/{pid}/smaps_rollup", "Pss:"), (f"/proc/{pid}/status", "VmRSS:")):
        try:
            for line in Path(path).read_text().splitlines():
                if line.startswith(key):
                    return int(line.split()[1]) / 1024
        except PermissionError:
            continue
    return 0.0


def glass_loaded() -> bool:
    return kwin("/Effects", "org.kde.kwin.Effects.isEffectLoaded", "fluctusglass") == "true"


def set_glass(on: bool) -> None:
    kwin("/Effects", "org.kde.kwin.Effects." + ("loadEffect" if on else "unloadEffect"), "fluctusglass")
    for _ in range(50):
        if glass_loaded() == on:
            return
        time.sleep(0.1)
    raise RuntimeError(f"could not set fluctusglass loaded={on}")


def find_pointer_path() -> tuple[float, float, float] | None:
    """Global logical (x0, x1, y) across the dock pill, from KWin's dock geometry + the effect's shapes."""
    token = f"FLUCTUSBENCH-{uuid.uuid4().hex[:8]}"
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "probe.js"
        script.write_text((HERE / "probe.js").read_text().replace("__TOKEN__", token))
        name = token.lower()
        sid = kwin("/Scripting", "org.kde.kwin.Scripting.loadScript", str(script), name)
        kwin(f"/Scripting/Script{sid}", "org.kde.kwin.Script.run")
        time.sleep(0.5)
        kwin("/Scripting", "org.kde.kwin.Scripting.unloadScript", name)
    log = subprocess.run(["journalctl", "--user", "--since", "-30s", "-o", "cat"], capture_output=True, text=True).stdout
    docks = [tuple(map(float, line.split()[1:5])) for line in log.splitlines() if line.startswith(token)]

    state = kwin("/Effects", "org.kde.kwin.Effects.debug", "fluctusglass", "state")
    rects = []
    for line in state.splitlines():
        line = line.strip()
        if line.startswith("rect="):
            pos, size = line.split()[0][5:], line.split()[1]
            x, y = map(float, pos.split(","))
            w, h = map(float, size.split("x"))
            rects.append((x, y, w, h))
    # A shape belongs to a dock when it fits inside that dock window; prefer the largest one.
    best = None
    for dx, dy, dw, dh in docks:
        for x, y, w, h in rects:
            if x >= 0 and y >= 0 and x + w <= dw + 1 and y + h <= dh + 1 and (best is None or w * h > best[2] * best[3]):
                best = (dx + x, dy + y, w, h)
    if best is None:
        return None
    x, y, w, h = best
    return (x + 8, x + w - 8, y + h / 2)


class Scenario:
    def __init__(self, name: str, qml_dir: Path, pointer: tuple[float, float, float] | None):
        self.name, self.qml_dir, self.pointer = name, qml_dir, pointer
        self.procs: list[subprocess.Popen] = []
        self.scripts: list[str] = []

    def _mpv(self, title: str, *extra: str) -> None:
        self.procs.append(subprocess.Popen(
            ["mpv", "--no-config", "--no-terminal", "--no-audio", f"--title={title}", *extra],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        time.sleep(1.5)

    def _script(self, qml: str) -> None:
        name = f"fluctusbench-{qml.lower()}"
        kwin("/Scripting", "org.kde.kwin.Scripting.loadDeclarativeScript", str(self.qml_dir / f"{qml}.qml"), name)
        kwin("/Scripting", "org.kde.kwin.Scripting.start")
        self.scripts.append(name)

    def setup(self) -> None:
        if self.name == "drag":
            self._mpv("fluctusbench-drag", "--idle", "--force-window=immediate", "--geometry=600x400")
            self._script("Drag")
        elif self.name == "video":
            self._mpv("fluctusbench-video", "--loop=inf", "av://lavfi:testsrc2=size=1280x720:rate=60")
            self._script("Cover")

    def tick(self, t: float) -> float:
        if self.name == "pointer" and self.pointer:
            x0, x1, y = self.pointer
            phase = (t * 0.5) % 2.0
            frac = phase if phase <= 1.0 else 2.0 - phase
            kwin("/Effects", "org.kde.kwin.Effects.debug", "fluctusglass", f"pointer {x0 + (x1 - x0) * frac:.0f} {y:.0f}")
            return 1 / 30
        return 0.25

    def teardown(self) -> None:
        for name in self.scripts:
            kwin("/Scripting", "org.kde.kwin.Scripting.unloadScript", name)
        for proc in self.procs:
            proc.terminate()
            try:
                proc.wait(3)
            except subprocess.TimeoutExpired:
                proc.kill()
        self.procs.clear()
        self.scripts.clear()


def measure(scenario: Scenario, seconds: float, kwin_pid: int, shell_pid: int) -> dict:
    scenario.setup()
    try:
        time.sleep(3)  # let window mapping / effect setup settle out of the window
        smi = None
        if shutil.which("nvidia-smi"):
            smi = subprocess.Popen(["nvidia-smi", "--query-gpu=utilization.gpu,power.draw,memory.used",
                                    "--format=csv,noheader,nounits", "-lms", "500"],
                                   stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        k0, s0, t0 = cpu_ticks(kwin_pid), cpu_ticks(shell_pid), time.monotonic()
        while (t := time.monotonic() - t0) < seconds:
            time.sleep(scenario.tick(t))
        k1, s1, dt = cpu_ticks(kwin_pid), cpu_ticks(shell_pid), time.monotonic() - t0
        rows = []
        if smi:
            smi.terminate()
            rows = [line.split(",") for line in smi.communicate()[0].splitlines() if line.count(",") == 2]
    finally:
        scenario.teardown()

    def avg(i: int) -> float | None:
        values = []
        for row in rows:
            try:
                values.append(float(row[i]))
            except ValueError:
                pass
        return statistics.fmean(values) if values else None

    return {
        "kwin_cpu_pct": 100 * (k1 - k0) / HZ / dt,
        "shell_cpu_pct": 100 * (s1 - s0) / HZ / dt,
        "gpu_util_pct": avg(0),
        "gpu_power_w": avg(1),
        "vram_mb": avg(2),
        "kwin_mem_mb": mem_mb(kwin_pid),
        "shell_mem_mb": mem_mb(shell_pid),
    }


def summarize(results: list[dict]) -> str:
    lines = []
    for scenario in SCENARIOS:
        rows = [r for r in results if r["scenario"] == scenario]
        if not rows:
            continue
        lines.append(f"\n{scenario}  (median of {len(rows) // 2} runs each; spread = min..max)")
        lines.append(f"  {'metric':<20}{'glass off':>18}{'glass on':>18}{'on - off':>12}")
        for key, label in METRICS:
            off = [r[key] for r in rows if not r["glass"] and r[key] is not None]
            on = [r[key] for r in rows if r["glass"] and r[key] is not None]
            if not off or not on:
                continue
            fmt = lambda v: f"{statistics.median(v):.1f} ({min(v):.1f}..{max(v):.1f})"
            delta = statistics.median(on) - statistics.median(off)
            lines.append(f"  {label:<20}{fmt(off):>18}{fmt(on):>18}{delta:>+12.1f}")
    return "\n".join(lines)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--reps", type=int, default=3, help="repetitions of each configuration (default 3)")
    parser.add_argument("--seconds", type=float, default=40, help="measurement window per scenario (default 40)")
    parser.add_argument("--scenarios", default=",".join(SCENARIOS), help="comma-separated subset to run")
    parser.add_argument("--out", type=Path, default=Path("fluctusbench-results.json"), help="raw results JSON")
    args = parser.parse_args()
    # Treat SIGTERM like Ctrl+C so the effect is always reloaded.
    signal.signal(signal.SIGTERM, signal.default_int_handler)

    for tool in ("qdbus6", "mpv", "journalctl"):
        if not shutil.which(tool):
            sys.exit(f"{tool} is required")
    if not glass_loaded():
        sys.exit("fluctusglass is not loaded; enable it first (just glass enable)")

    args.out.parent.mkdir(parents=True, exist_ok=True)
    # Scripts left loaded by an interrupted run would shadow the ones this run loads.
    for name in ("fluctusbench-drag", "fluctusbench-cover"):
        kwin("/Scripting", "org.kde.kwin.Scripting.unloadScript", name)

    scenarios = [s for s in args.scenarios.split(",") if s in SCENARIOS]
    kwin_pid, shell_pid = pid_of("kwin_wayland"), pid_of("plasmashell")
    pointer = find_pointer_path() if "pointer" in scenarios else None
    if "pointer" in scenarios and pointer is None:
        print("No dock glass shape found: skipping the pointer scenario.", file=sys.stderr)
        scenarios.remove("pointer")

    total = 2 * args.reps * len(scenarios) * (args.seconds + 6)
    print(f"Running ~{total / 60:.0f} min: {args.reps} reps x on/off x {scenarios}", flush=True)

    results: list[dict] = []
    # KWin's QML engine caches directory listings, so load scripts from a fresh copy of this folder.
    with tempfile.TemporaryDirectory(prefix="fluctusbench-") as tmp:
        qml_dir = Path(tmp)
        for qml in HERE.glob("*.qml"):
            shutil.copy(qml, qml_dir / qml.name)
        try:
            for rep in range(args.reps):
                for on in ((True, False) if rep % 2 == 0 else (False, True)):
                    set_glass(on)
                    time.sleep(5)
                    for name in scenarios:
                        row = measure(Scenario(name, qml_dir, pointer), args.seconds, kwin_pid, shell_pid)
                        row.update(rep=rep, glass=on, scenario=name)
                        results.append(row)
                        print(f"rep {rep} glass={'on ' if on else 'off'} {name:<8} "
                              f"kwin {row['kwin_cpu_pct']:5.1f}%  shell {row['shell_cpu_pct']:5.1f}%  "
                              f"gpu {row['gpu_util_pct'] or 0:4.1f}%  {row['gpu_power_w'] or 0:5.1f} W", flush=True)
                        args.out.write_text(json.dumps(results, indent=1))
        except KeyboardInterrupt:
            print("Interrupted.", file=sys.stderr)
        finally:
            set_glass(True)
            print(f"fluctusglass restored: {glass_loaded()}", flush=True)

    print(summarize(results))
    print(f"\nRaw results: {args.out}")


if __name__ == "__main__":
    main()
