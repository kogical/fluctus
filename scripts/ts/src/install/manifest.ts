// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Install records. Each installed component's files are listed in
// $XDG_STATE_HOME/com.kogical.fluctus/<component>.manifest. Reinstalling deletes those files first:
// plasmashell and KWin keep their plugins memory-mapped, and unlinking (rather than overwriting)
// them keeps the running session from crashing.
import {
  accessSync,
  constants,
  lstatSync,
  readdirSync,
  rmdirSync,
  unlinkSync,
} from "node:fs";
import path from "node:path";

import { $ } from "bun";

/** Only directories named after us are ever pruned, never shared system directories. */
export function ours(dir: string): boolean {
  return dir.includes("/com.kogical.") || /\/Kogical(\/|$)/.test(dir);
}

export function writable(dir: string): boolean {
  try {
    accessSync(dir, constants.W_OK);
    return true;
  } catch {
    return false;
  }
}

function present(file: string): boolean {
  try {
    lstatSync(file);
    return true;
  } catch {
    return false;
  }
}

/** The paths a manifest lists (CMake omits the final newline). */
export function parseManifest(text: string): string[] {
  return text.split("\n").filter((line) => line.length > 0);
}

/**
 * Our directories that may become empty once `files` are gone, deepest first, so removing them in
 * order also removes parents that only held them.
 */
export function prunable(files: readonly string[]): string[] {
  const dirs = new Set<string>();
  for (const file of files) {
    for (let dir = path.dirname(file); ours(dir); dir = path.dirname(dir))
      dirs.add(dir);
  }
  return [...dirs].toSorted(
    (a, b) => b.split("/").length - a.split("/").length || b.localeCompare(a),
  );
}

/**
 * Delete every file a manifest lists and prune the directories Fluctus owns, then delete the
 * manifest. Uses sudo only for files in directories you can't write, in one call each for files
 * and directories.
 */
export async function removeManifest(manifest: string): Promise<boolean> {
  const record = Bun.file(manifest);
  if (!(await record.exists())) return false;
  const files = parseManifest(await record.text()).filter(present);

  const asRoot = files.filter((file) => !writable(path.dirname(file)));
  for (const file of files) if (!asRoot.includes(file)) unlinkSync(file);
  if (asRoot.length > 0) await $`sudo rm -f -- ${asRoot}`;

  const dirs = prunable(parseManifest(await record.text())).filter(present);
  const rootDirs: string[] = [];
  for (const dir of dirs) {
    if (!writable(path.dirname(dir))) rootDirs.push(dir);
    else if (readdirSync(dir).length === 0) rmdirSync(dir);
  }
  if (rootDirs.length > 0)
    await $`sudo rmdir --ignore-fail-on-non-empty -- ${rootDirs}`.nothrow();

  await record.delete();
  console.log(`Removed the files listed in ${manifest}.`);
  return true;
}
