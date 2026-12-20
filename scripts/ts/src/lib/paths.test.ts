// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { describe, expect, test } from "bun:test";
import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  utimesSync,
  writeFileSync,
} from "node:fs";
import os from "node:os";
import path from "node:path";

import { migrateStateDir, STATE_DIR_NAME } from "./paths.ts";

describe("migrateStateDir", () => {
  test("renames legacy fluctus state dir to com.kogical.fluctus", () => {
    const tmp = mkdtempSync(path.join(os.tmpdir(), "fluctus-state-"));
    try {
      const oldDir = path.join(tmp, "fluctus");
      mkdirSync(oldDir, { recursive: true });
      writeFileSync(path.join(oldDir, "dock.manifest"), "/usr/lib/dock.so\n");
      writeFileSync(path.join(oldDir, "channel"), "main\n");

      const resolved = migrateStateDir(tmp);
      expect(resolved).toBe(path.join(tmp, STATE_DIR_NAME));
      expect(existsSync(oldDir)).toBe(false);
      expect(readFileSync(path.join(resolved, "dock.manifest"), "utf8")).toBe(
        "/usr/lib/dock.so\n",
      );
      expect(readFileSync(path.join(resolved, "channel"), "utf8")).toBe(
        "main\n",
      );
    } finally {
      rmSync(tmp, { recursive: true, force: true });
    }
  });

  test("merges when both dirs exist, keeping newer files and removing old dir", () => {
    const tmp = mkdtempSync(path.join(os.tmpdir(), "fluctus-state-"));
    try {
      const oldDir = path.join(tmp, "fluctus");
      const newDir = path.join(tmp, STATE_DIR_NAME);
      mkdirSync(oldDir, { recursive: true });
      mkdirSync(newDir, { recursive: true });

      const oldDock = path.join(oldDir, "dock.manifest");
      const newDock = path.join(newDir, "dock.manifest");
      const oldBattery = path.join(oldDir, "battery.manifest");
      writeFileSync(oldDock, "old\n");
      writeFileSync(newDock, "new\n");
      writeFileSync(oldBattery, "battery\n");
      // Make newDock strictly newer than oldDock.
      const earlier = new Date(Date.now() - 10_000);
      utimesSync(oldDock, earlier, earlier);

      const resolved = migrateStateDir(tmp);
      expect(resolved).toBe(newDir);
      expect(existsSync(oldDir)).toBe(false);
      expect(readFileSync(newDock, "utf8")).toBe("new\n");
      expect(readFileSync(path.join(newDir, "battery.manifest"), "utf8")).toBe(
        "battery\n",
      );
    } finally {
      rmSync(tmp, { recursive: true, force: true });
    }
  });
});
