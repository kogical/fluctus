// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { describe, expect, test } from "bun:test";
import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  rmSync,
  writeFileSync,
} from "node:fs";
import os from "node:os";
import path from "node:path";

import { ours, parseManifest, prunable, removeManifest } from "./manifest.ts";

describe("ours", () => {
  test("prunes only directories named after us", () => {
    expect(ours("/usr/share/plasma/plasmoids/com.kogical.fluctus.dock")).toBe(
      true,
    );
    expect(
      ours("/usr/share/plasma/plasmoids/com.kogical.fluctus.dock/contents/ui"),
    ).toBe(true);
    expect(ours("/usr/lib/qt6/qml/Kogical")).toBe(true);
    expect(ours("/usr/lib/qt6/qml/Kogical/FluctusGlass")).toBe(true);
    expect(ours("/usr/share/plasma/plasmoids")).toBe(false);
    expect(ours("/usr/lib/qt6/qml/KogicalStuff")).toBe(false);
  });
});

test("parseManifest drops the empty tail", () => {
  expect(parseManifest("/a\n/b")).toEqual(["/a", "/b"]);
  expect(parseManifest("/a\n/b\n")).toEqual(["/a", "/b"]);
});

test("prunable lists our directories deepest first", () => {
  expect(
    prunable([
      "/p/com.kogical.x/contents/ui/a.qml",
      "/p/com.kogical.x/metadata.json",
      "/usr/lib/libx.so",
    ]),
  ).toEqual([
    "/p/com.kogical.x/contents/ui",
    "/p/com.kogical.x/contents",
    "/p/com.kogical.x",
  ]);
});

test("removeManifest deletes the files, prunes our empty directories and the manifest", async () => {
  const tmp = mkdtempSync(path.join(os.tmpdir(), "fluctus-manifest-"));
  try {
    const applet = path.join(tmp, "plasmoids/com.kogical.fluctus.dock");
    mkdirSync(path.join(applet, "contents/ui"), { recursive: true });
    const files = [
      path.join(applet, "metadata.json"),
      path.join(applet, "contents/ui/main.qml"),
      path.join(tmp, "shared.so"),
    ];
    for (const file of files) writeFileSync(file, "x");
    writeFileSync(path.join(tmp, "keep.txt"), "x");
    const manifest = path.join(tmp, "dock.manifest");
    writeFileSync(
      manifest,
      `${files.join("\n")}\n${path.join(tmp, "gone-already.so")}`,
    );

    expect(await removeManifest(manifest)).toBe(true);
    expect(existsSync(applet)).toBe(false);
    expect(existsSync(path.join(tmp, "plasmoids"))).toBe(true);
    expect(existsSync(path.join(tmp, "shared.so"))).toBe(false);
    expect(existsSync(path.join(tmp, "keep.txt"))).toBe(true);
    expect(existsSync(manifest)).toBe(false);
    expect(await removeManifest(manifest)).toBe(false);
  } finally {
    rmSync(tmp, { recursive: true, force: true });
  }
});
