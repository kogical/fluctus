#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Turn the installed Fluctus Glass effect on or off in the running KWin, now and for later
// sessions, and restart it.
//
// Usage: bun src/glass/effect.ts enable|disable|reload
import path from "node:path";

import { $ } from "bun";

import { args, die, main, linuxOnly } from "../lib/cli.ts";
import { stateDir } from "../lib/paths.ts";
import { boldYellow, warn } from "../lib/term.ts";

export const EFFECT = "fluctusglass";

async function effects(
  method: "loadEffect" | "unloadEffect",
): Promise<boolean> {
  const call = $`dbus-send --session --print-reply --dest=org.kde.KWin /Effects org.kde.kwin.Effects.${method} string:${EFFECT}`;
  return (await call.nothrow().quiet()).exitCode === 0;
}

/** The step people miss, said loudly: KWin keeps running the effect code it loaded at login. */
export function reloginNotice(): void {
  warn("");
  warn(
    boldYellow(
      "┃ LOG OUT AND BACK IN to run the new Fluctus Glass build.",
      "stderr",
    ),
  );
  warn(
    boldYellow(
      "┃ KWin keeps running the effect code it loaded at login; until then you are testing the OLD build.",
      "stderr",
    ),
  );
  warn("");
}

/** Restart the effect in the running KWin. It keeps running the code KWin loaded at login. */
export async function reload(): Promise<void> {
  await effects("unloadEffect");
  if (!(await effects("loadEffect")))
    die(`KWin did not load ${EFFECT}. Is it installed (just glass install)?`);
  console.log(`Restarted ${EFFECT} in KWin.`);
  reloginNotice();
}

async function setEnabled(on: boolean): Promise<void> {
  await $`kwriteconfig6 --file kwinrc --group Plugins --key ${`${EFFECT}Enabled`} ${String(on)}`;
  await effects(on ? "loadEffect" : "unloadEffect");
}

export const enable = (): Promise<void> => setEnabled(true);
export const disable = (): Promise<void> => setEnabled(false);

/** Turn the effect off first when it is installed, so uninstalling never leaves KWin pointing at it. */
export async function disableIfInstalled(): Promise<void> {
  if (await Bun.file(path.join(stateDir(), "glass.manifest")).exists())
    await disable();
}

if (import.meta.main) {
  await main(import.meta.path, async () => {
    linuxOnly("Switching the glass effect");
    const verb = args({}).positionals[0];
    if (verb === "enable") await enable();
    else if (verb === "disable") await disable();
    else if (verb === "reload") await reload();
    else die("usage: effect.ts enable|disable|reload", 2);
  });
}
