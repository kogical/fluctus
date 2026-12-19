#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Runs a nested, fully isolated KWin (own D-Bus session, own config dir) with the freshly built
// Fluctus Glass effect loaded, plus the example backdrop and glass windows. The live session is
// never touched.
//
// Usage: just glass nested [options]
//   --screenshot <png>  save a screenshot of the nested session
//   --global            turn on global mode (glass behind every window)
//   --seconds <n>       stay up n seconds and report KWin's CPU time over them (~0: nothing repaints)
//   --scale <n>         output scale (default 1)
//   --windowed          show the nested session as a window instead of the virtual backend
//   --pointer "<x> <y>" move the effect's simulated pointer there before the screenshot
//
// Environment: FLUCTUS_NESTED_STAGE keeps the stage directory (logs) at that path;
// BACKDROP_IMAGE, ANIMATE, BLOCKS, SHOW_TEXT, FRAMELESS, DEMO_QML and EXTRA_POPUP tune the scene.
import {
  closeSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  openSync,
  readFileSync,
  rmSync,
  statSync,
  symlinkSync,
} from "node:fs";
import os from "node:os";
import path from "node:path";

import { $ } from "bun";

import {
  args,
  die,
  have,
  main,
  need,
  ROOT,
  str,
  linuxOnly,
} from "../lib/cli.ts";
import { buildDir } from "../lib/paths.ts";

const EXAMPLES = path.join(ROOT, "libs/glassclient/examples");

export interface NestedOptions {
  buildDir: string;
  screenshot?: string;
  global?: boolean;
  seconds?: number;
  scale?: number;
  windowed?: boolean;
  pointer?: string;
  /** Keep the stage (logs) at this path instead of a temporary directory. */
  stage?: string;
  backdropImage?: string;
  animate?: boolean;
  blocks?: boolean;
  showText?: boolean;
  frameless?: boolean;
  /** The glass window to show (default: libs/glassclient/examples/GlassDemo.qml). */
  demoQml?: string;
  extraPopup?: boolean;
}

/** The largest PNG wallpaper installed, as a default backdrop. */
function defaultWallpaper(): string {
  const glob = new Bun.Glob("*/contents/images/*.png");
  let best = { file: "", size: -1 };
  for (const file of glob.scanSync({
    cwd: "/usr/share/wallpapers",
    absolute: true,
  })) {
    const size = statSync(file).size;
    if (size > best.size) best = { file, size };
  }
  return best.file;
}

/** Qt 6's qmlscene: a plain `qmlscene` on PATH is often Qt 5's, which can't load the examples. */
const qmlscene = (): string =>
  existsSync("/usr/lib/qt6/bin/qmlscene")
    ? "/usr/lib/qt6/bin/qmlscene"
    : have("qmlscene6")
      ? "qmlscene6"
      : "qmlscene";

const qdbus = async (...call: string[]): Promise<string> =>
  (await $`timeout 5 qdbus6 ${call}`.nothrow().quiet())
    .text()
    .replaceAll("\n", " ")
    .trim();

/**
 * Stop every other process on the private bus. D-Bus starts helpers on demand (portals, the
 * secret service); once the bus is gone, systemd --user adopts them and they outlive the run.
 */
async function stopBusPeers(): Promise<void> {
  const names = (await $`qdbus6`.nothrow().quiet().text())
    .split("\n")
    .map((n) => n.trim())
    .filter((n) => n.startsWith(":"));
  for (const name of names) {
    const out =
      await $`qdbus6 org.freedesktop.DBus / org.freedesktop.DBus.GetConnectionUnixProcessID ${name}`
        .nothrow()
        .quiet();
    const pid = Number(out.text().trim());
    if (Number.isInteger(pid) && pid > 0 && pid !== process.pid) {
      try {
        process.kill(pid, "SIGTERM");
      } catch {
        // Already gone.
      }
    }
  }
}

/** Start the nested session and report; runs inside `dbus-run-session`. */
async function inner(o: NestedOptions & { stage: string }): Promise<void> {
  const logs: number[] = [];
  const spawn = (
    cmd: string[],
    log: string,
    env: Record<string, string> = {},
  ) => {
    const fd = openSync(path.join(o.stage, log), "w");
    logs.push(fd);
    return Bun.spawn({
      cmd,
      env: { ...process.env, ...env },
      stdio: ["ignore", fd, fd],
    });
  };

  const socket = `wayland-fluctus-glass-${process.pid}`;
  const backend = o.windowed ? [] : ["--virtual"];
  const kwin = spawn(
    [
      "kwin_wayland",
      ...backend,
      "--no-lockscreen",
      "--no-global-shortcuts",
      "--width",
      "1280",
      "--height",
      "800",
      "--scale",
      String(o.scale ?? 1),
      "--socket",
      socket,
    ],
    "kwin.log",
  );
  const runtime = Bun.env.XDG_RUNTIME_DIR ?? `/run/user/${os.userInfo().uid}`;
  for (
    let i = 0;
    i < 50 && !(await Bun.file(path.join(runtime, socket)).exists());
    i++
  )
    await Bun.sleep(100);

  // Everything from here on (clients, qdbus6, spectacle) talks to the nested KWin, never the live one.
  Object.assign(process.env, {
    WAYLAND_DISPLAY: socket,
    QT_QPA_PLATFORM: "wayland",
  });
  $.env(process.env);
  const clients = [
    spawn([qmlscene(), path.join(o.stage, "BackdropRun.qml")], "backdrop.log"),
  ];
  await Bun.sleep(1500);
  clients.push(
    spawn(
      [
        qmlscene(),
        "--transparent",
        o.demoQml ?? path.join(EXAMPLES, "GlassDemo.qml"),
      ],
      "demo.log",
    ),
  );
  if (o.extraPopup)
    clients.push(
      spawn([qmlscene(), path.join(EXAMPLES, "PlasmaPopup.qml")], "popup.log"),
    );
  await Bun.sleep(2500);

  console.log(`kwin alive: ${kwin.exitCode === null ? "yes" : "no"}`);
  console.log(
    `loaded effects: ${await qdbus("org.kde.KWin", "/Effects", "org.kde.kwin.Effects.loadedEffects")}`,
  );
  console.log(
    `glass info: ${await qdbus("com.kogical.Fluctus.Glass", "/com/kogical/Fluctus/Glass", "com.kogical.Fluctus.Glass1.GetInfo")}`,
  );
  if (o.pointer) {
    await $`qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.debug fluctusglass ${`pointer ${o.pointer}`}`
      .nothrow()
      .quiet();
    await Bun.sleep(500);
  }
  console.log("glass state:");
  console.log(
    (
      await $`timeout 5 qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.debug fluctusglass state`
        .nothrow()
        .quiet()
    ).text(),
  );
  if (o.screenshot) {
    const shot = await $`timeout 15 spectacle -b -n -f -o ${o.screenshot}`
      .nothrow()
      .quiet();
    await Bun.write(path.join(o.stage, "spectacle.log"), shot.stdout);
    console.log(
      shot.exitCode === 0 ? `screenshot: ${o.screenshot}` : "screenshot failed",
    );
  }
  if (o.seconds && o.seconds > 0) {
    // KWin CPU time over the idle window (ticks of 1/100 s): ~0 means nothing repaints.
    const ticks = () => {
      const fields =
        readFileSync(`/proc/${kwin.pid}/stat`, "utf8")
          .split(")")
          .at(-1)
          ?.trim()
          .split(/\s+/) ?? [];
      return Number(fields[11]) + Number(fields[12]);
    };
    const t0 = ticks();
    await Bun.sleep(o.seconds * 1000);
    console.log(`kwin cpu over ${o.seconds}s: ${ticks() - t0} ticks`);
  }

  for (const client of clients) client.kill();
  await stopBusPeers();
  kwin.kill();
  await kwin.exited;
  for (const fd of logs) closeSync(fd);

  const log = (name: string) =>
    readFileSync(path.join(o.stage, name), "utf8").split("\n");
  console.log("--- kwin log (glass) ---");
  console.log(
    log("kwin.log")
      .filter((l) => /glass|shader|error/i.test(l))
      .slice(0, 40)
      .join("\n"),
  );
  console.log("--- demo log ---");
  console.log(log("demo.log").slice(0, 20).join("\n"));
}

/** Run a nested KWin with the effect from `o.buildDir`. */
export async function runNested(o: NestedOptions): Promise<void> {
  need(["kwin_wayland", "dbus-run-session", "qdbus6"]);
  const build = path.resolve(o.buildDir);
  const keep = o.stage !== undefined;
  const stage = keep
    ? path.resolve(o.stage ?? "")
    : mkdtempSync(path.join(os.tmpdir(), "fluctus-glass-nested."));
  if (keep) rmSync(stage, { recursive: true, force: true });
  try {
    for (const dir of [
      "plugins/kwin/effects/plugins",
      "plugins/kwin/effects/configs",
      "qml",
      "config",
    ]) {
      mkdirSync(path.join(stage, dir), { recursive: true });
    }
    symlinkSync(
      path.join(build, "bin/fluctusglass.so"),
      path.join(stage, "plugins/kwin/effects/plugins/fluctusglass.so"),
    );
    symlinkSync(
      path.join(build, "libs/glassclient/qml/Kogical"),
      path.join(stage, "qml/Kogical"),
    );
    await Bun.write(
      path.join(stage, "config/kwinrc"),
      `[Plugins]\nblurEnabled=true\nfluctusglassEnabled=true\n\n[Effect-fluctusglass]\nGlobalMode=${o.global === true}\n`,
    );
    const wallpaper = o.backdropImage ?? defaultWallpaper();
    await Bun.write(
      path.join(stage, "BackdropRun.qml"),
      `import "file://${EXAMPLES}"\nBackdrop { imagePath: "${wallpaper}"; animate: ${flag(o.animate, true)}; showBlocks: ${flag(o.blocks, true)}; showText: ${flag(o.showText, true)}; frameless: ${flag(o.frameless, false)} }\n`,
    );

    const env = {
      ...Bun.env,
      XDG_CONFIG_HOME: path.join(stage, "config"),
      QT_PLUGIN_PATH: [path.join(stage, "plugins"), Bun.env.QT_PLUGIN_PATH]
        .filter(Boolean)
        .join(":"),
      QML_IMPORT_PATH: path.join(stage, "qml"),
      QT_LOGGING_RULES: "fluctus.glass*.debug=true;kwin_effect*.warning=true",
      FLUCTUS_NESTED_INNER: JSON.stringify({ ...o, stage }),
    };
    // Not Bun.$: that would wait for every process holding its output pipe, including stray ones.
    const run = Bun.spawn(
      ["dbus-run-session", "--", process.execPath, import.meta.path],
      {
        env,
        stdio: ["inherit", "inherit", "inherit"],
      },
    );
    if ((await run.exited) !== 0)
      die(`the nested session failed (exit ${run.exitCode})`);
  } finally {
    if (!keep) rmSync(stage, { recursive: true, force: true });
  }
}

const flag = (value: boolean | undefined, fallback: boolean): string =>
  String(value ?? fallback);

const envFlag = (name: string): boolean | undefined =>
  Bun.env[name] === undefined ? undefined : Bun.env[name] === "true";

if (import.meta.main) {
  await main(import.meta.path, async () => {
    linuxOnly("The nested KWin");
    const innerConfig = Bun.env.FLUCTUS_NESTED_INNER;
    if (innerConfig) {
      // UNSAFE-CAST(nested): runNested() wrote this JSON from a NestedOptions a moment ago, in this
      // same file. Remove if the options ever come from anywhere else; then validate them instead.
      // eslint-disable-next-line typescript/no-unsafe-type-assertion
      const options = JSON.parse(innerConfig) as unknown as NestedOptions & {
        stage: string;
      };
      await inner(options);
      return;
    }
    const a = args({
      screenshot: { type: "string" },
      global: { type: "boolean" },
      seconds: { type: "string" },
      scale: { type: "string" },
      windowed: { type: "boolean" },
      pointer: { type: "string" },
    });
    const o: NestedOptions = {
      buildDir: a.positionals[0] ?? buildDir(),
      global: a.options.global === true,
      windowed: a.options.windowed === true,
      seconds: Number(str(a, "seconds", "0")),
      scale: Number(str(a, "scale", "1")),
    };
    if (str(a, "screenshot")) o.screenshot = path.resolve(str(a, "screenshot"));
    if (str(a, "pointer")) o.pointer = str(a, "pointer");
    const env: Record<string, string | boolean | undefined> = {
      stage: Bun.env.FLUCTUS_NESTED_STAGE,
      backdropImage: Bun.env.BACKDROP_IMAGE,
      animate: envFlag("ANIMATE"),
      blocks: envFlag("BLOCKS"),
      showText: envFlag("SHOW_TEXT"),
      frameless: envFlag("FRAMELESS"),
      demoQml: Bun.env.DEMO_QML,
      extraPopup: envFlag("EXTRA_POPUP"),
    };
    for (const [key, value] of Object.entries(env))
      if (value !== undefined) Object.assign(o, { [key]: value });
    await runNested(o);
  });
}
