// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { afterEach, expect, test } from "bun:test";
import { mkdirSync, mkdtempSync, rmSync } from "node:fs";
import os from "node:os";
import path from "node:path";

import { ROOT } from "../lib/cli.ts";
import { bump, SPOTS } from "./bump.ts";
import { projectVersion } from "./version.ts";

let tmp = "";

afterEach(() => {
  if (tmp) rmSync(tmp, { recursive: true, force: true });
});

test("bump sets the version in every spot of the real tree, and only there", async () => {
  tmp = mkdtempSync(path.join(os.tmpdir(), "fluctus-bump-"));
  for (const spot of SPOTS) {
    mkdirSync(path.dirname(path.join(tmp, spot.file)), { recursive: true });
    await Bun.write(
      path.join(tmp, spot.file),
      Bun.file(path.join(ROOT, spot.file)),
    );
  }
  const changed = await bump(tmp, "9.8.7");
  expect(changed.toSorted()).toEqual(SPOTS.map((s) => s.file).toSorted());
  expect(await projectVersion(tmp)).toBe("9.8.7");
  const read = (file: string) => Bun.file(path.join(tmp, file)).text();
  expect(await read("packaging/arch/fluctus-git/PKGBUILD")).toContain(
    "pkgver=9.8.7.r0.g0000000\n",
  );
  const dock: unknown = JSON.parse(
    await read("extensions/dock/package/metadata.json"),
  );
  expect(dock).toMatchObject({
    KPlugin: { Name: "Fluctus Dock", Version: "9.8.7" },
  });
  expect(await read("Cargo.lock")).toContain(
    'name = "liquidglass"\nversion = "9.8.7"',
  );
  expect(await bump(tmp, "9.8.7")).toEqual([]);
});

test("every crate on the workspace's version is bumped in Cargo.lock", async () => {
  const lock = await Bun.file(path.join(ROOT, "Cargo.lock")).text();
  const spot = SPOTS.find((s) => s.file === "Cargo.lock");
  const bumped = spot?.set(lock, "9.8.7") ?? "";
  const manifests = new Bun.Glob("crates/*/Cargo.toml");
  for await (const file of manifests.scan(ROOT)) {
    const text = await Bun.file(path.join(ROOT, file)).text();
    if (!/^version\.workspace = true$/m.test(text)) continue;
    const name = /^name = "([^"]+)"$/m.exec(text)?.[1];
    expect(bumped).toContain(`name = "${name}"\nversion = "9.8.7"`);
  }
});
