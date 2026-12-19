#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Plays a scripted scene with a fake device in the installed Fluctus Battery, for recording
// README clips.
//
// Usage: just battery demo <action> [countdown]
//   start   restart plasmashell in demo mode, showing only the fake mouse at 0%
//   reset   put the mouse back at 0% without playing, ready for the next take
//   play    reset to 0%, then after a countdown (default 3 s, 0 for none) plug the mouse in and
//           charge it smoothly to 100%. Run it again to replay.
//   loop    the same, replayed every few seconds until Ctrl+C
//   stop    remove the scene; the widget goes back to real devices
import { existsSync, mkdirSync, renameSync, rmSync } from "node:fs";
import os from "node:os";
import path from "node:path";

import { $ } from "bun";

import { args, die, main, linuxOnly } from "../lib/cli.ts";
import { stopPlasmashell } from "../lib/plasma.ts";
import { ease } from "./ease.ts";

const FPS = 30;
const LOW = 0;
const HIGH = 100;
const dir = path.join(
  Bun.env.XDG_RUNTIME_DIR || `/run/user/${os.userInfo().uid}`,
  "fluctus",
);
const scene = path.join(dir, "battery-demo.json");

/** Write one frame atomically, so the widget never reads half a file. */
async function frame(
  percentage: number,
  charging: "charging" | "discharging" | "full",
): Promise<void> {
  const device = {
    id: "demo-mouse",
    name: "Keychron M6",
    vendor: "Keychron",
    model: "M6",
    category: "mouse",
    transport: "wireless_dongle",
    available: true,
    source: "demo",
    cells: [
      { role: "primary", percentage: Number(percentage.toFixed(2)), charging },
    ],
  };
  await Bun.write(`${scene}.tmp`, `${JSON.stringify([device])}\n`);
  renameSync(`${scene}.tmp`, scene);
}

/** Ease from `from` to `to` percent over `seconds`, one frame per 1/FPS. */
async function rise(from: number, to: number, seconds: number): Promise<void> {
  const frames = Math.trunc(seconds * FPS);
  for (let i = 1; i <= frames; i++) {
    await frame(ease(from, to, i / frames), "charging");
    await Bun.sleep(1000 / FPS);
  }
}

async function sceneOnce(): Promise<void> {
  await frame(LOW, "discharging");
  await Bun.sleep(1500);
  await frame(LOW, "charging");
  await Bun.sleep(600);
  await rise(LOW, HIGH, 4);
  await frame(HIGH, "full");
}

async function start(): Promise<void> {
  mkdirSync(dir, { recursive: true });
  await frame(LOW, "discharging");
  const systemd =
    (
      await $`systemctl --user is-active --quiet plasma-plasmashell.service`
        .nothrow()
        .quiet()
    ).exitCode === 0;
  if (systemd) {
    await $`systemctl --user set-environment FLUCTUS_BATTERY_DEMO=${scene}`;
    await $`systemctl --user restart plasma-plasmashell.service`;
    await $`systemctl --user unset-environment FLUCTUS_BATTERY_DEMO`;
  } else {
    await stopPlasmashell();
    Bun.spawn(["kstart", "plasmashell"], {
      env: { ...Bun.env, FLUCTUS_BATTERY_DEMO: scene },
      stdio: ["ignore", "ignore", "ignore"],
    }).unref();
  }
  console.log(
    "Demo mode on: Fluctus Battery shows only a fake Keychron M6. Next: just battery demo play",
  );
}

await main(import.meta.path, async () => {
  linuxOnly("The battery demo");
  const [action = "play", countdown = "3"] = args({}).positionals;
  switch (action) {
    case "start":
      await start();
      break;
    case "reset":
      if (!existsSync(dir)) die("Run 'just battery demo start' first.");
      await frame(LOW, "discharging");
      console.log(`Ready at ${LOW}%. Play with: just battery demo play`);
      break;
    case "play":
    case "loop":
      if (!(await Bun.file(scene).exists()))
        die("Run 'just battery demo start' first.");
      await frame(LOW, "discharging");
      if (Number(countdown) > 0) {
        console.log(
          `Start recording; the scene plays in ${countdown} seconds.`,
        );
        await Bun.sleep(Number(countdown) * 1000);
      } else await Bun.sleep(500); // let the ring settle back to the start
      if (action === "loop") {
        for (;;) {
          await sceneOnce();
          await Bun.sleep(2000);
          await frame(LOW, "discharging");
          await Bun.sleep(500);
        }
      }
      await sceneOnce();
      console.log(
        `Done, holding at ${HIGH}%. Replay with 'just battery demo play', or 'just battery demo stop'.`,
      );
      break;
    case "stop":
      rmSync(scene, { force: true });
      rmSync(`${scene}.tmp`, { force: true });
      console.log(
        "Demo scene removed: the widget is back to real devices. Restart plasmashell to leave demo mode entirely.",
      );
      break;
    default:
      die(
        "usage: just battery demo start|reset|play|loop|stop [countdown seconds]",
        2,
      );
  }
});
