#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// A/B resource benchmark for Fluctus Glass in the running session.
//
// Toggles only the `fluctusglass` KWin effect (stock Blur stays loaded, so "off" means plain blur
// where glass would be), runs scripted scenarios, and records:
//   - CPU time of kwin_wayland and plasmashell (cumulative /proc ticks over the window, not samples)
//   - memory: PSS where readable, else RSS (kwin_wayland's smaps are root-only)
//   - NVIDIA GPU utilization, board power and VRAM (nvidia-smi, if present)
//
// Scenarios (each runs --seconds):
//   idle     nothing happens
//   drag     a throwaway mpv window sweeps behind the dock (moving backdrop)
//   video    an mpv test pattern covering the whole output animates behind the dock
//   pointer  the effect's debug hook replays a pointer path over the dock pill
//
// Configurations alternate order every repetition to cancel drift. The effect is always reloaded at
// the end, even on error or Ctrl+C. Only windows this script opens are touched.
//
// Usage: just glass bench [--reps 3] [--seconds 40] [--scenarios idle,drag,video,pointer] [--out file.json]
import {
  copyFileSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
} from "node:fs";
import os from "node:os";
import path from "node:path";

import { $, type Subprocess } from "bun";

import { args, die, have, main, need, str, linuxOnly } from "../../lib/cli.ts";
import { buildDir } from "../../lib/paths.ts";
import { warn } from "../../lib/term.ts";
import { summarize } from "./summary.ts";

/** Clock ticks per second for /proc/<pid>/stat (USER_HZ, 100 on every Linux Fluctus runs on). */
const HZ = 100;
export const SCENARIOS = ["idle", "drag", "video", "pointer"] as const;
type Scenario = (typeof SCENARIOS)[number];
type Pointer = [x0: number, x1: number, y: number];

const kwin = async (...call: string[]): Promise<string> =>
  (await $`qdbus6 org.kde.KWin ${call}`.nothrow().quiet()).text().trim();

async function pidOf(name: string): Promise<number> {
  const out = (await $`pgrep -x ${name}`.nothrow().quiet())
    .text()
    .split(/\s+/)[0];
  if (!out) die(`${name} is not running`);
  return Number(out);
}

/** utime + stime of a process, in clock ticks. */
export function cpuTicks(stat: string): number {
  const fields = stat.split(")").at(-1)?.trim().split(/\s+/) ?? [];
  return Number(fields[11]) + Number(fields[12]);
}

function memMb(pid: number): number {
  for (const [file, key] of [
    [`/proc/${pid}/smaps_rollup`, "Pss:"],
    [`/proc/${pid}/status`, "VmRSS:"],
  ] as const) {
    try {
      const line = readFileSync(file, "utf8")
        .split("\n")
        .find((l) => l.startsWith(key));
      if (line) return Number(line.split(/\s+/)[1]) / 1024;
    } catch {
      // Not readable (kwin_wayland's smaps are root-only): try the next source.
    }
  }
  return 0;
}

const glassLoaded = async (): Promise<boolean> =>
  (await kwin(
    "/Effects",
    "org.kde.kwin.Effects.isEffectLoaded",
    "fluctusglass",
  )) === "true";

async function setGlass(on: boolean): Promise<void> {
  await kwin(
    "/Effects",
    `org.kde.kwin.Effects.${on ? "loadEffect" : "unloadEffect"}`,
    "fluctusglass",
  );
  for (let i = 0; i < 50; i++) {
    if ((await glassLoaded()) === on) return;
    await Bun.sleep(100);
  }
  die(`could not set fluctusglass loaded=${on}`);
}

/** Global logical (x0, x1, y) across the dock pill, from KWin's dock geometry and the effect's shapes. */
async function findPointerPath(): Promise<Pointer | undefined> {
  const token = `FLUCTUSBENCH-${crypto.randomUUID().slice(0, 8)}`;
  const tmp = mkdtempSync(path.join(os.tmpdir(), "fluctusbench-probe-"));
  try {
    const script = path.join(tmp, "probe.js");
    await Bun.write(
      script,
      (
        await Bun.file(path.join(import.meta.dir, "probe.js")).text()
      ).replaceAll("__TOKEN__", token),
    );
    const name = token.toLowerCase();
    const id = await kwin(
      "/Scripting",
      "org.kde.kwin.Scripting.loadScript",
      script,
      name,
    );
    await kwin(`/Scripting/Script${id}`, "org.kde.kwin.Script.run");
    await Bun.sleep(500);
    await kwin("/Scripting", "org.kde.kwin.Scripting.unloadScript", name);
  } finally {
    rmSync(tmp, { recursive: true, force: true });
  }
  const log = (
    await $`journalctl --user --since -30s -o cat`.nothrow().quiet()
  ).text();
  const docks = log
    .split("\n")
    .filter((l) => l.startsWith(token))
    .map((l) => l.split(/\s+/).slice(1, 5).map(Number));

  const rects: number[][] = [];
  for (const raw of (
    await kwin(
      "/Effects",
      "org.kde.kwin.Effects.debug",
      "fluctusglass",
      "state",
    )
  ).split("\n")) {
    const line = raw.trim();
    if (!line.startsWith("rect=")) continue;
    const [pos = "", size = ""] = line.split(/\s+/);
    rects.push([
      ...pos.slice(5).split(",").map(Number),
      ...size.split("x").map(Number),
    ]);
  }
  // A shape belongs to a dock when it fits inside that dock window; prefer the largest one.
  let best: number[] | undefined;
  for (const [dx = 0, dy = 0, dw = 0, dh = 0] of docks) {
    for (const [x = 0, y = 0, w = 0, h = 0] of rects) {
      const fits = x >= 0 && y >= 0 && x + w <= dw + 1 && y + h <= dh + 1;
      if (
        fits &&
        (best === undefined || w * h > (best[2] ?? 0) * (best[3] ?? 0))
      )
        best = [dx + x, dy + y, w, h];
    }
  }
  if (!best) return undefined;
  const [x = 0, y = 0, w = 0, h = 0] = best;
  return [x + 8, x + w - 8, y + h / 2];
}

class Run {
  private procs: Subprocess[] = [];
  private scripts: string[] = [];
  constructor(
    readonly name: Scenario,
    private qmlDir: string,
    private pointer: Pointer | undefined,
  ) {}

  private async mpv(title: string, ...extra: string[]): Promise<void> {
    this.procs.push(
      Bun.spawn(
        [
          "mpv",
          "--no-config",
          "--no-terminal",
          "--no-audio",
          `--title=${title}`,
          ...extra,
        ],
        {
          stdio: ["ignore", "ignore", "ignore"],
        },
      ),
    );
    await Bun.sleep(1500);
  }

  private async script(qml: string): Promise<void> {
    const name = `fluctusbench-${qml.toLowerCase()}`;
    await kwin(
      "/Scripting",
      "org.kde.kwin.Scripting.loadDeclarativeScript",
      path.join(this.qmlDir, `${qml}.qml`),
      name,
    );
    await kwin("/Scripting", "org.kde.kwin.Scripting.start");
    this.scripts.push(name);
  }

  async setup(): Promise<void> {
    if (this.name === "drag") {
      await this.mpv(
        "fluctusbench-drag",
        "--idle",
        "--force-window=immediate",
        "--geometry=600x400",
      );
      await this.script("Drag");
    } else if (this.name === "video") {
      await this.mpv(
        "fluctusbench-video",
        "--loop=inf",
        "av://lavfi:testsrc2=size=1280x720:rate=60",
      );
      await this.script("Cover");
    }
  }

  /** Do one step at time `t`; returns how long to wait before the next. */
  async tick(t: number): Promise<number> {
    if (this.name === "pointer" && this.pointer) {
      const [x0, x1, y] = this.pointer;
      const phase = (t * 0.5) % 2;
      const frac = phase <= 1 ? phase : 2 - phase;
      await kwin(
        "/Effects",
        "org.kde.kwin.Effects.debug",
        "fluctusglass",
        `pointer ${Math.round(x0 + (x1 - x0) * frac)} ${Math.round(y)}`,
      );
      return 1 / 30;
    }
    return 0.25;
  }

  async teardown(): Promise<void> {
    for (const name of this.scripts)
      await kwin("/Scripting", "org.kde.kwin.Scripting.unloadScript", name);
    for (const proc of this.procs) {
      proc.kill();
      const stopped = await Promise.race([
        proc.exited.then(() => true),
        Bun.sleep(3000).then(() => false),
      ]);
      if (!stopped) proc.kill("SIGKILL");
    }
    this.procs = [];
    this.scripts = [];
  }
}

export type Row = Record<string, number | boolean | string | null>;

const stat = (pid: number): number =>
  cpuTicks(readFileSync(`/proc/${pid}/stat`, "utf8"));

async function measure(
  run: Run,
  seconds: number,
  kwinPid: number,
  shellPid: number,
): Promise<Row> {
  await run.setup();
  let rows: number[][] = [];
  const avg = (i: number): number | null => {
    const values = rows
      .map((r) => r[i])
      .filter((v): v is number => v !== undefined && Number.isFinite(v));
    return values.length > 0
      ? values.reduce((a, b) => a + b, 0) / values.length
      : null;
  };
  try {
    await Bun.sleep(3000); // let window mapping and effect setup settle out of the window
    const smi = have("nvidia-smi")
      ? Bun.spawn(
          [
            "nvidia-smi",
            "--query-gpu=utilization.gpu,power.draw,memory.used",
            "--format=csv,noheader,nounits",
            "-lms",
            "500",
          ],
          { stdout: "pipe", stderr: "ignore" },
        )
      : undefined;
    const [k0, s0] = [stat(kwinPid), stat(shellPid)];
    const t0 = performance.now();
    for (let t = 0; t < seconds; t = (performance.now() - t0) / 1000)
      await Bun.sleep((await run.tick(t)) * 1000);
    const [k1, s1, dt] = [
      stat(kwinPid),
      stat(shellPid),
      (performance.now() - t0) / 1000,
    ];
    if (smi) {
      smi.kill();
      rows = (await new Response(smi.stdout).text())
        .split("\n")
        .filter((l) => l.split(",").length === 3)
        .map((l) => l.split(",").map(Number));
    }
    return {
      kwin_cpu_pct: (100 * (k1 - k0)) / HZ / dt,
      shell_cpu_pct: (100 * (s1 - s0)) / HZ / dt,
      gpu_util_pct: avg(0),
      gpu_power_w: avg(1),
      vram_mb: avg(2),
      kwin_mem_mb: memMb(kwinPid),
      shell_mem_mb: memMb(shellPid),
    };
  } finally {
    await run.teardown();
  }
}

await main(import.meta.path, async () => {
  linuxOnly("The glass benchmark");
  const a = args({
    reps: { type: "string" },
    seconds: { type: "string" },
    scenarios: { type: "string" },
    out: { type: "string" },
  });
  const reps = Number(str(a, "reps", "3"));
  const seconds = Number(str(a, "seconds", "40"));
  const out = path.resolve(str(a, "out", path.join(buildDir(), "bench.json")));
  need(["qdbus6", "mpv", "journalctl"]);
  if (!(await glassLoaded()))
    die("fluctusglass is not loaded; enable it first (just glass enable)");

  mkdirSync(path.dirname(out), { recursive: true });
  // Scripts left loaded by an interrupted run would shadow the ones this run loads.
  for (const name of ["fluctusbench-drag", "fluctusbench-cover"])
    await kwin("/Scripting", "org.kde.kwin.Scripting.unloadScript", name);

  const scenarios = str(a, "scenarios", SCENARIOS.join(","))
    .split(",")
    .filter((s): s is Scenario => (SCENARIOS as readonly string[]).includes(s));
  const [kwinPid, shellPid] = [
    await pidOf("kwin_wayland"),
    await pidOf("plasmashell"),
  ];
  const pointer = scenarios.includes("pointer")
    ? await findPointerPath()
    : undefined;
  if (scenarios.includes("pointer") && !pointer) {
    warn("No dock glass shape found: skipping the pointer scenario.");
    scenarios.splice(scenarios.indexOf("pointer"), 1);
  }
  console.log(
    `Running ~${Math.round((2 * reps * scenarios.length * (seconds + 6)) / 60)} min: ${reps} reps x on/off x ${scenarios.join(",")}`,
  );

  const results: Row[] = [];
  let interrupted = false;
  const stop = () => {
    interrupted = true;
  };
  process.on("SIGINT", stop);
  process.on("SIGTERM", stop);
  // KWin's QML engine caches directory listings, so load scripts from a fresh copy of this folder.
  const qmlDir = mkdtempSync(path.join(os.tmpdir(), "fluctusbench-"));
  try {
    for (const qml of new Bun.Glob("*.qml").scanSync({
      cwd: import.meta.dir,
    })) {
      copyFileSync(path.join(import.meta.dir, qml), path.join(qmlDir, qml));
    }
    outer: for (let rep = 0; rep < reps; rep++) {
      for (const on of rep % 2 === 0 ? [true, false] : [false, true]) {
        await setGlass(on);
        await Bun.sleep(5000);
        for (const name of scenarios) {
          if (interrupted) break outer;
          const row: Row = {
            ...(await measure(
              new Run(name, qmlDir, pointer),
              seconds,
              kwinPid,
              shellPid,
            )),
            rep,
            glass: on,
            scenario: name,
          };
          results.push(row);
          const n = (key: string) => Number(row[key] ?? 0).toFixed(1);
          console.log(
            `rep ${rep} glass=${on ? "on " : "off"} ${name.padEnd(8)} kwin ${n("kwin_cpu_pct").padStart(5)}%  shell ${n("shell_cpu_pct").padStart(5)}%  gpu ${n("gpu_util_pct").padStart(4)}%  ${n("gpu_power_w").padStart(5)} W`,
          );
          await Bun.write(out, JSON.stringify(results, null, 1));
        }
      }
    }
    if (interrupted) warn("Interrupted.");
  } finally {
    rmSync(qmlDir, { recursive: true, force: true });
    await setGlass(true);
    console.log(`fluctusglass restored: ${await glassLoaded()}`);
  }
  console.log(summarize(results, SCENARIOS));
  console.log(`\nRaw results: ${out}`);
});
