#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Build, test and lint, for the whole repository or one component. Every component shares one
// CMake tree per preset (build/<preset>) and one Cargo target/ directory.
//
// Usage: bun src/build/cli.ts <verb> [component]
//   build        build everything, or one component's plugins
//   test         every test (the Rust crates, then all C++ tests), or one component's C++ tests
//   test-san     the C++ tests under AddressSanitizer + UndefinedBehaviorSanitizer
//   fmt          rustfmt over the Rust crates
//   lint         rustfmt --check, clang-tidy over our C++ sources, plus clippy
//   reconfigure  run CMake's configure step again (after installing libraries or changing options)
//   clean        delete build/ and target/ (install records are kept)
import { rmSync } from "node:fs";
import path from "node:path";
import { $ } from "bun";
import { glassSkipped } from "../doctor/glass-skipped.ts";
import { args, die, main, need, ROOT } from "../lib/cli.ts";
import {
  compile,
  configure,
  ctest,
  glassConfigured,
  particlesConfigured,
} from "../lib/cmake.ts";
import {
  COMPONENTS,
  type ComponentName,
  isComponent,
  NAMES,
} from "../lib/components.ts";
import { buildDir, preset, SAN_PRESET } from "../lib/paths.ts";
import { crateVerb } from "../rust/cli.ts";

/** Our C++ sources, as the regular expression run-clang-tidy matches against absolute paths. */
const TIDY_SOURCES = `^${ROOT}/(extensions/(dock|battery|updater|media)/src|libs/glassclient|libs/mpris|extensions/glass/(src|kcm)|extensions/particles/effect/(src|kcm))/.*\\.cpp$`;

/** Stop with the reason when CMake skipped Fluctus Glass (missing KWin or Vulkan headers). */
async function needGlass(p: string): Promise<void> {
  await configure(p);
  if (await glassConfigured(p)) return;
  await glassSkipped(p);
  process.exit(1);
}

async function needParticles(p: string): Promise<void> {
  await configure(p);
  if (await particlesConfigured(p)) return;
  await glassSkipped(p);
  process.exit(1);
}

async function componentVerb(verb: string, name: ComponentName): Promise<void> {
  const c = COMPONENTS[name];
  const p = verb === "test-san" ? SAN_PRESET : preset();
  if (name === "glass") await needGlass(p);
  if (name === "particles") await needParticles(p);
  if (verb === "build") await compile(p, c.targets);
  else if (verb === "test" || verb === "test-san") {
    await compile(p, c.tests);
    await ctest(p, name);
  } else die(`'${verb}' works on the whole repository only`, 2);
}

export async function lint(): Promise<void> {
  await $`cargo fmt --all --check`.cwd(ROOT);
  need(["run-clang-tidy"], "part of clang-tools-extra / clang");
  await compile(preset());
  await crateVerb("liquidglass", "lint");
  await crateVerb("particles", "lint");
  await crateVerb("scintilla", "lint");
  // Qt adds this GCC-only flag to GCC builds; clang-tidy (always clang) rejects it.
  await $`run-clang-tidy -quiet -removed-arg=-mno-direct-extern-access -p ${buildDir()} ${TIDY_SOURCES}`;
}

async function repoVerb(verb: string): Promise<void> {
  switch (verb) {
    case "build":
      await compile(preset());
      break;
    case "test":
      await crateVerb("liquidglass", "test");
      await crateVerb("particles", "test");
      await crateVerb("scintilla", "test");
      await compile(preset());
      await ctest(preset());
      break;
    case "test-san":
      await compile(SAN_PRESET);
      await ctest(SAN_PRESET);
      break;
    case "fmt":
      await $`cargo fmt --all`.cwd(ROOT);
      break;
    case "lint":
      await lint();
      break;
    case "reconfigure":
      await configure(preset(), true);
      break;
    case "clean":
      rmSync(path.join(ROOT, "build"), { recursive: true, force: true });
      rmSync(path.join(ROOT, "target"), { recursive: true, force: true });
      console.log("Deleted build/ and target/.");
      break;
    default:
      die(`unknown verb '${verb}'`, 2);
  }
}

if (import.meta.main) {
  await main(import.meta.path, async () => {
    const [verb = "", name] = args({}).positionals;
    if (name === undefined) await repoVerb(verb);
    else if (isComponent(name)) await componentVerb(verb, name);
    else die(`unknown component '${name}' (${NAMES.join(", ")})`, 2);
  });
}
