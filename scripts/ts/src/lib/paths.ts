// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Where things are. Settings come from the environment:
//   FLUCTUS_PREFIX   install prefix                     (default /usr)
//   FLUCTUS_PRESET   CMake preset in CMakePresets.json  (default release)
import {
  existsSync,
  readdirSync,
  renameSync,
  rmdirSync,
  statSync,
  unlinkSync,
} from "node:fs";
import os from "node:os";
import path from "node:path";

import { ROOT } from "./cli.ts";

export const STATE_DIR_NAME = "com.kogical.fluctus";
const LEGACY_STATE_DIR_NAME = "fluctus";

export const prefix = (): string => Bun.env.FLUCTUS_PREFIX || "/usr";
export const preset = (): string => Bun.env.FLUCTUS_PRESET || "release";
export const SAN_PRESET = "debug-asan-ubsan";

/** The CMake build tree of a preset. */
export const buildDir = (p: string = preset()): string =>
  path.join(ROOT, "build", p);

/**
 * Migrates install state from the old `<base>/fluctus` folder to
 * `<base>/com.kogical.fluctus`, returning the new path. Safe to call repeatedly.
 */
export function migrateStateDir(base: string): string {
  const nextDir = path.join(base, STATE_DIR_NAME);
  const oldDir = path.join(base, LEGACY_STATE_DIR_NAME);
  if (!existsSync(oldDir)) return nextDir;

  try {
    if (!existsSync(nextDir)) {
      renameSync(oldDir, nextDir);
      return nextDir;
    }
    for (const entry of readdirSync(oldDir)) {
      const from = path.join(oldDir, entry);
      const to = path.join(nextDir, entry);
      if (!existsSync(to)) {
        renameSync(from, to);
      } else if (statSync(from).mtimeMs > statSync(to).mtimeMs) {
        renameSync(from, to);
      } else {
        unlinkSync(from);
      }
    }
    if (readdirSync(oldDir).length === 0) {
      rmdirSync(oldDir);
    }
  } catch {
    // Non-fatal (e.g. read-only state home): fall back to using nextDir as-is.
  }
  return nextDir;
}

/** Install records (manifests and versions) and the update channel. */
export const stateDir = (): string =>
  migrateStateDir(
    Bun.env.XDG_STATE_HOME || path.join(os.homedir(), ".local/state"),
  );

export const configDir = (): string =>
  Bun.env.XDG_CONFIG_HOME || path.join(os.homedir(), ".config");

/** The path of `file` relative to the repository root, for messages. */
export const rel = (file: string): string => path.relative(ROOT, file);
