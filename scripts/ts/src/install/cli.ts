#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Build, install, uninstall and update Fluctus components. With no component, the verb covers
// every component that can be built here (Fluctus Glass only when CMake found KWin).
//
// Usage: bun src/install/cli.ts install|uninstall|update [component ...] [restart=ask|yes|no]
//          [channel=stable|main]
//   component  dock, battery, updater, media or glass
//   restart    update only: restart plasmashell afterwards (default ask)
//   channel    update of everything only: `stable` follows the newest release, `main` the main
//              branch. Saved for next time; the default is `stable`. See channel.ts.
//
// Installing asks for sudo when the prefix ($FLUCTUS_PREFIX, default /usr) is not writable.
import { mkdirSync, rmSync, unlinkSync } from "node:fs";
import path from "node:path";

import { $ } from "bun";

import { glassSkipped } from "../doctor/glass-skipped.ts";
import { disableIfInstalled, reload } from "../glass/effect.ts";
import {
  disableIfInstalled as disableParticlesIfInstalled,
  reload as reloadParticles,
} from "../particles/effect.ts";
import { args, die, main, oneOf, str, linuxOnly } from "../lib/cli.ts";
import {
  compile,
  configure,
  glassConfigured,
  particlesConfigured,
} from "../lib/cmake.ts";
import {
  APPLETS,
  type ComponentName,
  COMPONENTS,
  isApplet,
  isComponent,
  NAMES,
} from "../lib/components.ts";
import { buildDir, prefix, preset, stateDir } from "../lib/paths.ts";
import {
  type Restart,
  restartMode,
  restartPlasmashell,
} from "../lib/plasma.ts";
import { checkoutVersion } from "../release/version.ts";
import { CHANNELS, follow, saveChannel, savedChannel } from "./channel.ts";
import { finishDockUpdate, legacyManifest } from "./dock-migrate.ts";
import { removeManifest, writable } from "./manifest.ts";

const manifestOf = (name: ComponentName): string =>
  path.join(stateDir(), `${name}.manifest`);

const versionOf = (name: ComponentName): string =>
  path.join(stateDir(), `${name}.version`);

/** Install one built component, replacing (unlinking) the files of its previous install. */
async function installComponent(
  name: ComponentName,
  version: string,
): Promise<void> {
  await removeManifest(manifestOf(name));
  const sudo = writable(prefix()) ? [] : ["sudo"];
  await $`${sudo} cmake --install ${buildDir()} --prefix ${prefix()} --component ${name}`;
  mkdirSync(stateDir(), { recursive: true });
  const record = path.join(buildDir(), `install_manifest_${name}.txt`);
  await Bun.write(manifestOf(name), Bun.file(record));
  await Bun.write(versionOf(name), `${version}\n`);
  unlinkSync(record);
  console.log(`Installed ${name} (${version}) into ${prefix()}.`);
}

/**
 * Build what `names` need and install them. With `all`, Fluctus Glass is skipped with a notice
 * when CMake didn't find KWin; asked for by name, that is an error. Returns what was installed.
 */
export async function install(
  names: ComponentName[],
  all: boolean,
): Promise<ComponentName[]> {
  const p = preset();
  await configure(p);
  if (names.includes("glass") && !(await glassConfigured(p))) {
    await glassSkipped(p);
    if (!all) process.exit(1);
    names = names.filter((name) => name !== "glass");
  }
  if (names.includes("particles") && !(await particlesConfigured(p))) {
    await glassSkipped(p);
    if (!all) process.exit(1);
    names = names.filter((name) => name !== "particles");
  }
  await compile(
    p,
    names.flatMap((name) => COMPONENTS[name].targets),
  );
  const version = await checkoutVersion();
  for (const name of names) await installComponent(name, version);
  return names;
}

export async function uninstall(names: ComponentName[]): Promise<void> {
  for (const name of names) {
    if (name === "glass") await disableIfInstalled();
    if (name === "particles") await disableParticlesIfInstalled();
    await removeManifest(manifestOf(name));
    rmSync(versionOf(name), { force: true });
    if (name === "dock") await removeManifest(legacyManifest());
  }
}

/** Reinstall, restart the glass effect, and restart plasmashell according to `restart`. */
export async function update(
  names: ComponentName[],
  all: boolean,
  restart: Restart,
): Promise<void> {
  const installed = await install(names, all);
  if (installed.includes("glass")) await reload();
  if (installed.includes("particles")) await reloadParticles();
  if (installed.includes("dock")) await finishDockUpdate(restart);
  else if (installed.some((name) => isApplet(name)))
    await restartPlasmashell(restart);
}

if (import.meta.main) {
  await main(import.meta.path, async () => {
    linuxOnly("Installing Fluctus");
    const a = args({
      restart: { type: "string", default: "ask" },
      channel: { type: "string" },
    });
    const [verb, ...rest] = a.positionals;
    const restart = restartMode(str(a, "restart", "ask"));
    for (const name of rest)
      if (!isComponent(name))
        die(`unknown component '${name}' (${NAMES.join(", ")})`, 2);
    const names =
      rest.length > 0
        ? rest.filter(isComponent)
        : [...APPLETS, "glass" as const, "particles" as const];
    const all = rest.length === 0;

    if (verb === "install") await install(names, all);
    else if (verb === "uninstall") await uninstall(names);
    else if (verb === "update") {
      // Following a channel moves the whole checkout, so only an update of everything does it.
      if (all && !Bun.env.FLUCTUS_FOLLOWED) {
        const asked = str(a, "channel");
        const channel = asked
          ? oneOf("channel", asked, CHANNELS)
          : await savedChannel();
        await saveChannel(channel);
        if (await follow(channel)) {
          // Run the rest with the scripts of the version just checked out.
          const again = Bun.spawn(
            [
              process.execPath,
              import.meta.path,
              "update",
              `restart=${restart}`,
            ],
            {
              env: { ...process.env, FLUCTUS_FOLLOWED: "1" },
              stdio: ["inherit", "inherit", "inherit"],
            },
          );
          process.exit(await again.exited);
        }
      } else if (str(a, "channel"))
        die("channel= applies only to `just update` of everything", 2);
      await update(names, all, restart);
    } else
      die(
        "usage: cli.ts install|uninstall|update [component ...] [restart=ask|yes|no]",
        2,
      );
  });
}
