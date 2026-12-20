#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Runs a nested, fully isolated KWin (own D-Bus session, own config dir) with the freshly built
// Fluctus Particles effect loaded and sample windows so snow accumulation can be verified without
// touching the live session.
//
// Usage: just particles nested [options]
//   --screenshot <png>  save a screenshot after snow accumulates
//   --seconds <n>       how many seconds to let snow fall before capturing (default 4)
//   --scale <n>         output scale (default 1)
//   --windowed          show the nested session in a window instead of the virtual backend
//   --pick              turn on click-to-ignore highlight preview before capturing
import {
  closeSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  openSync,
  readFileSync,
  rmSync,
  symlinkSync,
} from "node:fs";
import os from "node:os";
import path from "node:path";

import { $ } from "bun";

import { args, die, have, linuxOnly, main, need, str } from "../lib/cli.ts";
import { buildDir } from "../lib/paths.ts";

export interface NestedOptions {
  buildDir: string;
  screenshot?: string;
  seconds?: number;
  scale?: number;
  windowed?: boolean;
  pick?: boolean;
}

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
        // Already exited.
      }
    }
  }
}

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

  const socket = `wayland-fluctus-particles-${process.pid}`;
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

  Object.assign(process.env, {
    WAYLAND_DISPLAY: socket,
    QT_QPA_PLATFORM: "wayland",
  });
  $.env(process.env);

  const clients = [
    spawn([qmlscene(), path.join(o.stage, "Scene.qml")], "scene.log"),
  ];

  if (o.windowed && o.seconds === undefined) {
    console.log(
      "Nested KWin running — drag the demo windows around, sweep the cursor across snowcaps, or close the window when done.",
    );
    await kwin.exited;
    for (const client of clients) client.kill();
    await stopBusPeers();
    for (const fd of logs) closeSync(fd);
    return;
  }

  await Bun.sleep(Math.max(1, o.seconds ?? 4) * 1000);

  if (o.pick) {
    await $`qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.debug fluctusparticles ${"pointer 640 420"}`
      .nothrow()
      .quiet();
    await $`qdbus6 com.kogical.Fluctus.Particles /com/kogical/Fluctus/Particles com.kogical.Fluctus.Particles1.StartIgnorePicker`
      .nothrow()
      .quiet();
    await Bun.sleep(400);
  }

  console.log(`kwin alive: ${kwin.exitCode === null ? "yes" : "no"}`);
  console.log(
    `loaded effects: ${await qdbus("org.kde.KWin", "/Effects", "org.kde.kwin.Effects.loadedEffects")}`,
  );
  console.log(
    `particles stats: ${await qdbus("org.kde.KWin", "/Effects", "org.kde.kwin.Effects.debug", "fluctusparticles", "stats")}`,
  );
  console.log(
    `particles state: ${await qdbus("com.kogical.Fluctus.Particles", "/com/kogical/Fluctus/Particles", "com.kogical.Fluctus.Particles1.GetState")}`,
  );

  if (o.screenshot) {
    const shot = await $`timeout 15 spectacle -b -n -f -o ${o.screenshot}`
      .nothrow()
      .quiet();
    console.log(
      shot.exitCode === 0 ? `screenshot: ${o.screenshot}` : "screenshot failed",
    );
  }

  for (const client of clients) client.kill();
  await stopBusPeers();
  kwin.kill();
  await kwin.exited;
  for (const fd of logs) closeSync(fd);

  const log = readFileSync(path.join(o.stage, "kwin.log"), "utf8").split("\n");
  console.log("--- kwin log (particles) ---");
  console.log(
    log
      .filter((l) => /particles|shader|error|gl/i.test(l))
      .slice(0, 30)
      .join("\n"),
  );
}

export async function runNested(o: NestedOptions): Promise<void> {
  need(["kwin_wayland", "dbus-run-session", "qdbus6"]);
  const build = path.resolve(o.buildDir);
  const stage = mkdtempSync(
    path.join(os.tmpdir(), "fluctus-particles-nested."),
  );
  try {
    mkdirSync(path.join(stage, "plugins/kwin/effects/plugins"), {
      recursive: true,
    });
    mkdirSync(path.join(stage, "config"), { recursive: true });
    symlinkSync(
      path.join(build, "bin/fluctusparticles.so"),
      path.join(stage, "plugins/kwin/effects/plugins/fluctusparticles.so"),
    );
    await Bun.write(
      path.join(stage, "config/kwinrc"),
      `[Plugins]\nfluctusparticlesEnabled=true\n\n[Effect-fluctusparticles]\nEnabled=true\nIntensity=1.6\nAccumulationRate=2.0\nMaxSnowHeight=22.0\n`,
    );
    await Bun.write(
      path.join(stage, "Scene.qml"),
      `import QtQuick
import QtQuick.Window

Window {
    visible: true
    x: 160
    y: 260
    width: 500
    height: 300
    title: "Fluctus Particles Demo"
    color: "#1b2434"

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#233148" }
            GradientStop { position: 1.0; color: "#151d2a" }
        }
        Column {
            anchors.centerIn: parent
            spacing: 10
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Fluctus Particles · Snow"
                color: "#e6f0ff"
                font.pixelSize: 22
                font.weight: Font.Medium
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Snow falls behind open windows · Sweep cursor over drifts"
                color: "#9db4d2"
                font.pixelSize: 13
            }
        }
    }

    Window {
        visible: true
        x: 740
        y: 190
        width: 340
        height: 220
        title: "Second Window"
        color: "#222938"

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#2c364a" }
                GradientStop { position: 1.0; color: "#1c222e" }
            }
            Text {
                anchors.centerIn: parent
                text: "Drag me around — snow stays\\ncleanly behind windows"
                horizontalAlignment: Text.AlignHCenter
                color: "#c8d8ee"
                font.pixelSize: 15
            }
        }
    }
}
`,
    );

    const env = {
      ...Bun.env,
      XDG_CONFIG_HOME: path.join(stage, "config"),
      QT_PLUGIN_PATH: [path.join(stage, "plugins"), Bun.env.QT_PLUGIN_PATH]
        .filter(Boolean)
        .join(":"),
      QT_LOGGING_RULES:
        "fluctus.particles*.debug=true;kwin_effect*.warning=true",
      FLUCTUS_PARTICLES_NESTED_INNER: JSON.stringify({ ...o, stage }),
    };
    const run = Bun.spawn(
      ["dbus-run-session", "--", process.execPath, import.meta.path],
      { env, stdio: ["inherit", "inherit", "inherit"] },
    );
    const code = await run.exited;
    if (code !== 0) die(`nested KWin exited with status ${code}`, code);
  } finally {
    rmSync(stage, { recursive: true, force: true });
  }
}

if (import.meta.main) {
  await main(import.meta.path, async () => {
    const raw = Bun.env.FLUCTUS_PARTICLES_NESTED_INNER;
    if (raw) {
      // UNSAFE-CAST(nested-inner): JSON round-tripped from the parent invocation above.
      // eslint-disable-next-line typescript/no-unsafe-type-assertion
      const options = JSON.parse(raw) as unknown as NestedOptions & {
        stage: string;
      };
      await inner(options);
      return;
    }
    linuxOnly("Running nested KWin");
    const a = args({
      screenshot: { type: "string" },
      seconds: { type: "string" },
      scale: { type: "string" },
      windowed: { type: "boolean" },
      pick: { type: "boolean" },
    });
    const opts: NestedOptions = {
      buildDir: buildDir(),
      windowed: a.options.windowed === true,
      pick: a.options.pick === true,
    };
    const shot = str(a, "screenshot");
    if (shot) opts.screenshot = path.resolve(shot);
    const secs = str(a, "seconds");
    if (secs) opts.seconds = Number(secs);
    const scale = str(a, "scale");
    if (scale) opts.scale = Number(scale);
    await runNested(opts);
  });
}
