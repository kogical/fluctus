#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Cargo commands for the two workspace crates. Builds share the workspace's target/ directory
// with CMake, so each crate compiles once per profile.
//
// Usage: bun src/rust/cli.ts <crate> <verb>
//   liquidglass  test | test-gpu | check | lint | header | qt-core | doc
//   particles    test | check | lint | header | doc
//   scintilla    test | check | lint | doc
import { $ } from "bun";

import { args, die, main, ROOT } from "../lib/cli.ts";

type Step = { env?: Record<string, string>; cargo: string[] };

const CRATES: Record<string, Record<string, Step[]>> = {
  liquidglass: {
    // The unit tests: CPU core and shader code generation.
    test: [{ cargo: ["test"] }],
    // Also the headless GPU tests (needs a working Vulkan or OpenGL driver).
    "test-gpu": [{ cargo: ["test", "--features", "wgpu"] }],
    // Type-check the OpenGL backend and the C ABI the KWin effect links.
    check: [
      { cargo: ["check", "--no-default-features", "--features", "gl,ffi"] },
    ],
    lint: [
      { cargo: ["clippy", "--no-default-features", "--features", "gl,ffi"] },
    ],
    // Regenerate the C header include/liquidglass.h.
    header: [
      { cargo: ["build", "--no-default-features", "--features", "ffi"] },
    ],
    // Regenerate libs/liquidglass-qml/shaders/liquidglass_core.glsl from shaders/optics.wgsl.
    "qt-core": [
      {
        env: { LIQUIDGLASS_BLESS: "1" },
        cargo: ["test", "--lib", "qt_core_glsl_is_up_to_date"],
      },
    ],
    doc: [
      { cargo: ["doc", "--no-deps", "--features", "gl,ffi,wgpu", "--open"] },
    ],
  },
  particles: {
    test: [{ cargo: ["test"] }],
    check: [
      { cargo: ["check", "--no-default-features", "--features", "gl,ffi"] },
    ],
    lint: [
      {
        cargo: [
          "clippy",
          "--no-default-features",
          "--features",
          "gl,ffi",
          "--",
          "-D",
          "warnings",
        ],
      },
    ],
    header: [
      { cargo: ["build", "--no-default-features", "--features", "ffi"] },
    ],
    doc: [{ cargo: ["doc", "--no-deps", "--features", "gl,ffi", "--open"] }],
  },
  scintilla: {
    test: [
      { cargo: ["check", "--no-default-features"] },
      { cargo: ["test"] },
      { cargo: ["test", "--all-features"] },
    ],
    check: [
      { cargo: ["check", "--no-default-features"] },
      { cargo: ["check", "--all-features"] },
    ],
    lint: [
      { cargo: ["clippy", "--no-default-features", "--", "-D", "warnings"] },
      {
        cargo: [
          "clippy",
          "--all-targets",
          "--all-features",
          "--",
          "-D",
          "warnings",
        ],
      },
    ],
    doc: [{ cargo: ["doc", "--no-deps", "--all-features", "--open"] }],
  },
};

/** Run one verb on one crate, from the workspace root. */
export async function crateVerb(crate: string, verb: string): Promise<void> {
  const steps = CRATES[crate]?.[verb];
  if (!steps) die(`unknown recipe '${verb}' for crate '${crate}'`, 2);
  for (const step of steps) {
    // `--locked` and `-p` go before a `--` that hands the rest to clippy.
    const split = step.cargo.indexOf("--");
    const [head, tail] =
      split < 0
        ? [step.cargo, []]
        : [step.cargo.slice(0, split), step.cargo.slice(split)];
    const [command, ...flags] = head;
    await $`cargo ${command ?? ""} --locked -p ${crate} ${flags} ${tail}`
      .cwd(ROOT)
      .env({ ...Bun.env, ...step.env });
  }
}

if (import.meta.main) {
  await main(import.meta.path, async () => {
    const [crate = "", verb = ""] = args({}).positionals;
    await crateVerb(crate, verb);
  });
}
