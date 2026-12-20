// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { describe, expect, test } from "bun:test";
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import os from "node:os";
import path from "node:path";

import {
  buildWizardCommands,
  detectExtensionStatus,
  resolveWizardArgs,
} from "./model.ts";

describe("fluctus wizard helpers", () => {
  test("detects installed manifests, legacy dock manifest, and glass KWin cache", () => {
    const tmp = mkdtempSync(path.join(os.tmpdir(), "fluctus-wiz-"));
    try {
      const stateDir = path.join(tmp, "state");
      const buildDir = path.join(tmp, "build");
      const legacy = path.join(tmp, "legacy.txt");
      mkdirSync(stateDir, { recursive: true });
      mkdirSync(buildDir, { recursive: true });
      writeFileSync(
        path.join(stateDir, "battery.manifest"),
        "/usr/lib/battery",
      );
      writeFileSync(path.join(stateDir, "media.manifest"), "/usr/lib/media");
      writeFileSync(legacy, "/usr/share/legacy");
      writeFileSync(
        path.join(buildDir, "CMakeCache.txt"),
        "CMAKE_BUILD_TYPE:STRING=Release\n",
      );

      const statuses = detectExtensionStatus({
        stateDir,
        buildDir,
        legacyDockManifest: legacy,
      });
      const byId = new Map(statuses.map((s) => [s.id, s]));

      expect(byId.get("dock")?.installed).toBe(true);
      expect(byId.get("dock")?.legacyInstalled).toBe(true);
      expect(byId.get("battery")?.installed).toBe(true);
      expect(byId.get("media")?.installed).toBe(true);
      expect(byId.get("updater")?.installed).toBe(false);
      expect(byId.get("glass")?.buildable).toBe(false);
    } finally {
      rmSync(tmp, { recursive: true, force: true });
    }
  });

  test("plans single-pass install/update commands with restart and enableGlass", () => {
    const updates = buildWizardCommands(
      "update",
      ["dock", "battery", "media", "glass"],
      { restartPlasmashell: true },
    );
    expect(updates).toEqual([
      {
        args: [
          "bun",
          "scripts/ts/src/install/cli.ts",
          "update",
          "dock",
          "battery",
          "media",
          "glass",
          "restart=yes",
        ],
        label: "update dock, battery, media, glass (restart=yes)",
      },
    ]);

    const installs = buildWizardCommands("install", ["dock", "glass"], {
      enableGlass: true,
    });
    expect(installs.map((c) => c.label)).toEqual([
      "install dock, glass",
      "just glass enable",
    ]);
  });

  test("validates autonomous --json flags and allows --dry-run without --yes", () => {
    expect(
      resolveWizardArgs({
        action: "install",
        extensions: "dock,media,dock",
        yes: true,
        json: true,
        dryRun: false,
        enableGlass: false,
      }),
    ).toEqual({
      ok: true,
      value: {
        action: "install",
        extensions: ["dock", "media"],
        confirmed: true,
        enableGlass: false,
        dryRun: false,
        json: true,
      },
    });

    expect(
      resolveWizardArgs({
        action: "uninstall",
        extensions: "dock",
        yes: false,
        json: true,
        dryRun: true,
        enableGlass: false,
      }).ok,
    ).toBe(true);

    expect(
      resolveWizardArgs({
        action: "install",
        extensions: "dock",
        yes: false,
        json: true,
        dryRun: false,
        enableGlass: false,
      }).ok,
    ).toBe(false);

    expect(
      resolveWizardArgs({
        action: "install",
        extensions: "nope",
        yes: true,
        json: true,
        dryRun: false,
        enableGlass: false,
      }).ok,
    ).toBe(false);
  });
});
