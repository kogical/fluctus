// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Where things are. Settings come from the environment:
//   FLUCTUS_PREFIX   install prefix                     (default /usr)
//   FLUCTUS_PRESET   CMake preset in CMakePresets.json  (default release)
import os from "node:os";
import path from "node:path";

import { ROOT } from "./cli.ts";

export const prefix = (): string => Bun.env.FLUCTUS_PREFIX || "/usr";
export const preset = (): string => Bun.env.FLUCTUS_PRESET || "release";
export const SAN_PRESET = "debug-asan-ubsan";

/** The CMake build tree of a preset. */
export const buildDir = (p: string = preset()): string =>
  path.join(ROOT, "build", p);

/** Install records (one manifest per component) and the update channel. */
export const stateDir = (): string =>
  path.join(
    Bun.env.XDG_STATE_HOME || path.join(os.homedir(), ".local/state"),
    "fluctus",
  );

export const configDir = (): string =>
  Bun.env.XDG_CONFIG_HOME || path.join(os.homedir(), ".config");

/** The path of `file` relative to the repository root, for messages. */
export const rel = (file: string): string => path.relative(ROOT, file);
