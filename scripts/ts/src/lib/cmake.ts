// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The one CMake tree per preset: configure it once, build targets, run CTest, and read what the
// configure step recorded in CMakeCache.txt.
import path from "node:path";

import { $ } from "bun";

import { have, ROOT } from "./cli.ts";
import { buildDir, prefix } from "./paths.ts";

/** Configure a preset once; later builds re-run CMake by themselves when needed. */
export async function configure(p: string, force = false): Promise<void> {
  if (
    !force &&
    (await Bun.file(path.join(buildDir(p), "build.ninja")).exists())
  )
    return;
  await $`cmake --preset ${p} -DCMAKE_INSTALL_PREFIX=${prefix()}`.cwd(ROOT);
}

/**
 * Let rustup install the pinned toolchain before Ninja starts several cargos at once: each would
 * try to install it, and they break each other's half-finished install. Costs nothing once it is
 * there. Not every component needs cargo, so a failure is left to the build to report.
 */
async function prepareCargo(): Promise<void> {
  if (have("cargo")) await $`cargo --version`.cwd(ROOT).nothrow();
}

/** Build `targets` (everything when empty). */
export async function compile(
  p: string,
  targets: readonly string[] = [],
): Promise<void> {
  await configure(p);
  await prepareCargo();
  const only = targets.length > 0 ? ["--target", ...targets] : [];
  await $`cmake --build --preset ${p} ${only}`.cwd(ROOT);
}

/** Run the CTest suite of a preset, optionally only the tests carrying `label`. */
export async function ctest(p: string, label = ""): Promise<void> {
  const only = label ? ["--label-regex", `^${label}$`] : [];
  await $`ctest --preset ${p} ${only}`.cwd(ROOT);
}

/** The value of `key` in a CMakeCache.txt, or undefined. */
export async function cacheValue(
  p: string,
  key: string,
): Promise<string | undefined> {
  const file = Bun.file(path.join(buildDir(p), "CMakeCache.txt"));
  if (!(await file.exists())) return undefined;
  return parseCache(await file.text())[key];
}

/** `KEY:TYPE=value` lines of a CMakeCache.txt, keyed by KEY. */
export function parseCache(text: string): Record<string, string> {
  const out: Record<string, string> = {};
  for (const line of text.split("\n")) {
    const match = /^([^#/][^:=]*):[A-Z]+=(.*)$/.exec(line);
    if (match?.[1] !== undefined && match[2] !== undefined)
      out[match[1]] = match[2];
  }
  return out;
}

/** True when CMake found what Fluctus Glass needs (it records the KWin version it builds against). */
export async function glassConfigured(p: string): Promise<boolean> {
  return (await cacheValue(p, "FLUCTUS_GLASS_KWIN_VERSION")) !== undefined;
}

/** True when CMake found KWin for the Fluctus Particles effect. */
export async function particlesConfigured(p: string): Promise<boolean> {
  return (await cacheValue(p, "FLUCTUS_PARTICLES_KWIN_VERSION")) !== undefined;
}
