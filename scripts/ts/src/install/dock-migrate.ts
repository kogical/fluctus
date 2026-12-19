// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// After a dock update: remove what the pre-monorepo install (applet id com.kogical.fluctus) left
// behind, move panels that still use that id to com.kogical.fluctus.dock, and restart plasmashell.
// plasmashell rewrites its config on exit, so the panels are only edited while it is stopped.
import { rmdirSync } from "node:fs";
import os from "node:os";
import path from "node:path";

import { COMPONENTS } from "../lib/components.ts";
import { configDir } from "../lib/paths.ts";
import {
  plasmashellRunning,
  type Restart,
  restartPlasmashell,
  shouldRestart,
} from "../lib/plasma.ts";
import { warn } from "../lib/term.ts";
import { removeManifest } from "./manifest.ts";

const LEGACY_APPLET = "com.kogical.fluctus";
const APPLET = COMPONENTS.dock.applet ?? "com.kogical.fluctus.dock";

export const legacyManifest = (): string =>
  path.join(
    Bun.env.XDG_STATE_HOME || path.join(os.homedir(), ".local/state"),
    "fluctus-plasma/install_manifest.txt",
  );

const appletsrc = (): string =>
  path.join(configDir(), "plasma-org.kde.plasma.desktop-appletsrc");

/** The panel config with every legacy applet id moved over, or undefined when there is none. */
export function migrated(config: string): string | undefined {
  const line = `plugin=${LEGACY_APPLET}`;
  if (!config.split("\n").includes(line)) return undefined;
  return config
    .split("\n")
    .map((l) => (l === line ? `plugin=${APPLET}` : l))
    .join("\n");
}

async function migratePanels(): Promise<void> {
  const file = appletsrc();
  const updated = migrated(await Bun.file(file).text());
  if (updated === undefined) return;
  await Bun.write(`${file}.fluctus-backup`, Bun.file(file));
  await Bun.write(file, updated);
  console.log(
    `Moved your docks to ${APPLET} (backup: ${file}.fluctus-backup).`,
  );
}

export async function removeLegacyInstall(): Promise<void> {
  await removeManifest(legacyManifest());
  try {
    rmdirSync(path.dirname(legacyManifest()));
  } catch {
    // Not there, or not empty: leave it.
  }
}

export async function finishDockUpdate(mode: Restart): Promise<void> {
  await removeLegacyInstall();
  const file = Bun.file(appletsrc());
  const migrate =
    (await file.exists()) && migrated(await file.text()) !== undefined;

  if (!(await plasmashellRunning())) {
    // Nothing running that could overwrite the config: migrate right away.
    if (migrate) await migratePanels();
    return;
  }
  if (!(await shouldRestart(mode))) {
    if (migrate)
      warn(
        "Your panels still use the old applet id. Run 'just dock update restart=yes' to move them.",
      );
    return;
  }
  await restartPlasmashell("yes", migrate ? migratePanels : undefined);
}
