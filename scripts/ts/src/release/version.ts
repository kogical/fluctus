#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Print the version of this checkout: `0.3.0` on a release tag, `0.3.0+4.gabc1234` four commits
// after it, with `.dirty` when files are modified. Before the first tag it is the version in
// CMakeLists.txt with `-dev`.
//
// Usage: just version
import path from "node:path";

import { $ } from "bun";

import { main, ROOT } from "../lib/cli.ts";

/** The version the next release will carry: `project(fluctus VERSION …)` in the root CMakeLists.txt. */
export async function projectVersion(root = ROOT): Promise<string> {
  const cmake = await Bun.file(path.join(root, "CMakeLists.txt")).text();
  const match = /project\(fluctus\s+VERSION\s+(\d+\.\d+\.\d+)/.exec(cmake);
  if (!match?.[1])
    throw new Error("no `project(fluctus VERSION x.y.z)` in CMakeLists.txt");
  return match[1];
}

/** Turn `git describe --long --dirty` output for a `vX.Y.Z` tag into a version. */
export function fromDescribe(describe: string): string | undefined {
  const match = /^v(\d+\.\d+\.\d+)-(\d+)-g([0-9a-f]+)(-dirty)?$/.exec(
    describe.trim(),
  );
  if (!match) return undefined;
  const [, version, ahead, sha, dirty] = match;
  if (ahead === "0" && !dirty) return version;
  return `${version}+${ahead}.g${sha}${dirty ? ".dirty" : ""}`;
}

/** The version of the checkout at `root`, as described at the top of this file. */
export async function checkoutVersion(root = ROOT): Promise<string> {
  const describe =
    await $`git describe --tags --long --dirty --abbrev=7 --match ${"v[0-9]*"}`
      .cwd(root)
      .nothrow()
      .quiet();
  const tagged =
    describe.exitCode === 0 ? fromDescribe(describe.text()) : undefined;
  if (tagged) return tagged;
  const sha = (
    await $`git rev-parse --short=7 HEAD`.cwd(root).nothrow().quiet().text()
  ).trim();
  return `${await projectVersion(root)}-dev${sha ? `+g${sha}` : ""}`;
}

if (import.meta.main) {
  await main(import.meta.path, async () => {
    console.log(await checkoutVersion());
  });
}
