// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The running Plasma session: is plasmashell up, stop and start it (through systemd when Plasma
// runs that way), and the restart=ask|yes|no setting every update recipe takes.
import os from "node:os";

import { $ } from "bun";

import { oneOf } from "./cli.ts";
import { confirm } from "./term.ts";

export type Restart = "ask" | "yes" | "no";

/** Parse a restart setting; `restart=yes` (how just passes it) works as well as `yes`. */
export const restartMode = (value: string): Restart =>
  oneOf("restart", value.replace(/^restart=/, ""), [
    "ask",
    "yes",
    "no",
  ] as const);

const uid = String(os.userInfo().uid);

export async function plasmashellRunning(): Promise<boolean> {
  return (
    (await $`pgrep -u ${uid} -x plasmashell`.nothrow().quiet()).exitCode === 0
  );
}

async function viaSystemd(): Promise<boolean> {
  return (
    (
      await $`systemctl --user is-active --quiet plasma-plasmashell.service`
        .nothrow()
        .quiet()
    ).exitCode === 0
  );
}

/** Stop plasmashell and wait (up to 10 s) until it has exited. Returns how to start it again. */
export async function stopPlasmashell(): Promise<() => Promise<void>> {
  const systemd = await viaSystemd();
  if (systemd) await $`systemctl --user stop plasma-plasmashell.service`;
  else await $`kquitapp6 plasmashell`.nothrow();
  for (let i = 0; i < 50 && (await plasmashellRunning()); i++)
    await Bun.sleep(200);
  return systemd
    ? async () =>
        void (await $`systemctl --user start plasma-plasmashell.service`)
    : () =>
        Promise.resolve(
          Bun.spawn(["kstart", "plasmashell"], {
            stdio: ["ignore", "ignore", "ignore"],
          }).unref(),
        );
}

/**
 * Decide whether to restart a running plasmashell: false when it isn't running or the answer is
 * no. `ask` asks on a terminal.
 */
export async function shouldRestart(mode: Restart): Promise<boolean> {
  if (!(await plasmashellRunning())) return false;
  if (mode === "ask") return confirm("Restart plasmashell now?");
  return mode === "yes";
}

/** Restart plasmashell according to `mode`; `whileStopped` runs between stop and start. */
export async function restartPlasmashell(
  mode: Restart,
  whileStopped?: () => Promise<void>,
): Promise<boolean> {
  if (!(await shouldRestart(mode))) return false;
  const start = await stopPlasmashell();
  await whileStopped?.();
  await start();
  console.log("Restarted plasmashell.");
  return true;
}
