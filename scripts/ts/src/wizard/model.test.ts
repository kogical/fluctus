// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { describe, expect, test } from "bun:test";
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import os from "node:os";
import path from "node:path";

import {
  buildFailureExcerpt,
  buildManageCommands,
  buildWizardCommands,
  confirmPromptCopy,
  detectExtensionStatus,
  type ExtensionStatus,
  formatActionPlanLines,
  formatManageOptionHint,
  formatNextSteps,
  formatStatusLines,
  formatVersionHeader,
  missingExtensions,
  outdatedExtensions,
  planAfterFollow,
  planManageChanges,
  resolveWizardArgs,
  type WizardVersionInfo,
} from "./model.ts";

function makeStatuses(
  installed: readonly string[],
  options: {
    glassBuildable?: boolean;
    versions?: Partial<Record<string, string>>;
  } = {},
): ExtensionStatus[] {
  const installedSet = new Set(installed);
  return (["dock", "battery", "updater", "media", "glass"] as const).map(
    (id) => ({
      id,
      installed: installedSet.has(id),
      installedVersion: installedSet.has(id)
        ? options.versions?.[id]
        : undefined,
      legacyInstalled: false,
      buildable: id === "glass" ? (options.glassBuildable ?? true) : true,
      manifestPath: `/tmp/state/${id}.manifest`,
    }),
  );
}

const labels = (...args: Parameters<typeof planAfterFollow>): string[] =>
  planAfterFollow(...args).map((c) => c.label);

const STABLE_INFO: WizardVersionInfo = {
  checkoutVersion: "0.3.1",
  channel: "stable",
  latestRelease: "v0.3.1",
  branch: "",
  tag: "v0.3.1",
  dirty: false,
  movable: true,
};

describe("fluctus wizard helpers", () => {
  test("detects installed manifests, versions, legacy dock manifest, and glass KWin cache", () => {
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
      writeFileSync(path.join(stateDir, "battery.version"), "0.3.0\n");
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
      expect(byId.get("battery")?.installedVersion).toBe("0.3.0");
      expect(byId.get("media")?.installed).toBe(true);
      expect(byId.get("media")?.installedVersion).toBeUndefined();
      expect(byId.get("updater")?.installed).toBe(false);
      expect(byId.get("glass")?.buildable).toBe(false);
      expect(outdatedExtensions(statuses, "0.3.1").map((s) => s.id)).toEqual([
        "battery",
      ]);
    } finally {
      rmSync(tmp, { recursive: true, force: true });
    }
  });

  test("diffs desired extensions into install, uninstall, update, and kept sets", () => {
    const statuses = makeStatuses(["dock", "battery", "updater"]);
    const mixed = planManageChanges(
      statuses,
      ["glass", "dock", "media"],
      ["dock"],
    );
    expect(mixed).toEqual({
      desired: ["dock", "media", "glass"],
      toInstall: ["media", "glass"],
      toUninstall: ["battery", "updater"],
      toUpdate: ["dock"],
      kept: ["dock"],
    });

    const removeAll = planManageChanges(statuses, []);
    expect(removeAll).toEqual({
      desired: [],
      toInstall: [],
      toUninstall: ["dock", "battery", "updater"],
      toUpdate: [],
      kept: [],
    });

    const noop = planManageChanges(statuses, ["updater", "dock", "battery"]);
    expect(noop.toInstall).toEqual([]);
    expect(noop.toUninstall).toEqual([]);
    expect(noop.toUpdate).toEqual([]);
    expect(noop.kept).toEqual(["dock", "battery", "updater"]);
  });

  test("plans manage commands with uninstall before channel follow and install, and glass enable", () => {
    const statuses = makeStatuses(["dock", "updater"]);
    const commands = buildWizardCommands(
      "manage",
      ["dock", "media", "glass"],
      { enableGlass: true, channel: "stable", followChannel: true },
      statuses,
    );
    expect(commands).toEqual([
      {
        args: ["bun", "scripts/ts/src/install/cli.ts", "uninstall", "updater"],
        label: "uninstall updater",
      },
      {
        args: ["bun", "scripts/ts/src/install/channel.ts", "follow", "stable"],
        label: "follow stable channel",
      },
      {
        args: [
          "bun",
          "scripts/ts/src/install/cli.ts",
          "install",
          "media",
          "glass",
        ],
        label: "install media, glass",
      },
      {
        args: ["just", "glass", "enable"],
        label: "just glass enable",
      },
    ]);

    // Aligned version update alongside new install runs update for kept outdated extensions.
    const aligned = buildManageCommands(
      planManageChanges(statuses, ["dock", "media"], ["dock"]),
      { restartPlasmashell: true },
    );
    expect(aligned.map((c) => c.label)).toEqual([
      "uninstall updater",
      "install media",
      "update dock (restart=yes)",
    ]);

    // Uninstall-only manage never follows a channel.
    const removeOnly = buildManageCommands(
      planManageChanges(statuses, ["dock"]),
      { channel: "stable", followChannel: true },
    );
    expect(removeOnly.map((c) => c.label)).toEqual(["uninstall updater"]);

    expect(
      buildManageCommands(planManageChanges(statuses, ["dock", "updater"]), {
        enableGlass: true,
        channel: "stable",
        followChannel: true,
      }),
    ).toEqual([]);
  });

  test("plans single-pass install/update commands with channel follow, restart, and enableGlass", () => {
    const updates = buildWizardCommands(
      "update",
      ["dock", "battery", "media", "glass"],
      { restartPlasmashell: true, channel: "main", followChannel: true },
    );
    expect(updates).toEqual([
      {
        args: ["bun", "scripts/ts/src/install/channel.ts", "follow", "main"],
        label: "follow main channel",
      },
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

  test("leaves out extensions the followed release doesn't ship", () => {
    const root = mkdtempSync(path.join(os.tmpdir(), "fluctus-wiz-"));
    try {
      mkdirSync(path.join(root, "extensions", "dock"), { recursive: true });
      const missing = missingExtensions(root, ["dock", "particles"]);
      expect(missing).toEqual(["particles"]);

      const options = {
        restartPlasmashell: true,
        channel: "stable",
        followChannel: true,
      } as const;
      expect(labels("update", ["dock", "particles"], options, missing)).toEqual(
        ["update dock (restart=yes)"],
      );
      expect(labels("update", ["particles"], options, missing)).toEqual([]);

      // The uninstall already ran before the checkout moved.
      const plan = planManageChanges(
        makeStatuses(["dock", "updater"]),
        ["dock", "media", "particles"],
        ["dock"],
      );
      expect(labels("manage", plan.desired, options, missing, plan)).toEqual([
        "install media",
        "update dock (restart=yes)",
      ]);
    } finally {
      rmSync(root, { recursive: true, force: true });
    }
  });

  test("finds the failed build step above the visible tail", () => {
    const noise = Array.from({ length: 30 }, (_, i) => `   Compiling c${i}`);
    const lines = [
      "[1/3] Building Rust liquidglass staticlib",
      "FAILED: [code=101] target/release-ffi/libliquidglass.a",
      "cd /repo && cargo build --very-long",
      "   Compiling heck v0.5.0",
      "error[E0514]: found crate `heck` compiled by an incompatible version of rustc",
      "  = help: please recompile that crate using this compiler",
      "error: could not compile `cbindgen`",
      "[2/3] Building Rust scintilla staticlib",
      ...noise,
      "ninja: build stopped: subcommand failed.",
    ];
    expect(buildFailureExcerpt(lines, 25)).toEqual([
      "FAILED: [code=101] target/release-ffi/libliquidglass.a",
      "error[E0514]: found crate `heck` compiled by an incompatible version of rustc",
      "  = help: please recompile that crate using this compiler",
      "error: could not compile `cbindgen`",
    ]);
    expect(buildFailureExcerpt(lines, 25, 1)).toEqual([
      "FAILED: [code=101] target/release-ffi/libliquidglass.a",
      "error[E0514]: found crate `heck` compiled by an incompatible version of rustc",
    ]);
    // Already on screen, or not a build failure.
    expect(buildFailureExcerpt(lines, 100)).toEqual([]);
    expect(buildFailureExcerpt(noise, 25)).toEqual([]);
  });

  test("validates autonomous --json flags, --channel, manage=none, and dry-run", () => {
    expect(
      resolveWizardArgs({
        action: "manage",
        extensions: "none",
        channel: "stable",
        yes: true,
        json: true,
        dryRun: false,
        enableGlass: false,
      }),
    ).toEqual({
      ok: true,
      value: {
        action: "manage",
        extensions: [],
        channel: "stable",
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
        channel: "main",
        yes: true,
        json: true,
        dryRun: false,
        enableGlass: false,
      }).ok,
    ).toBe(false);

    expect(
      resolveWizardArgs({
        action: "update",
        extensions: "dock",
        channel: "nightly",
        yes: true,
        json: true,
        dryRun: false,
        enableGlass: false,
      }).ok,
    ).toBe(false);

    expect(
      resolveWizardArgs({
        action: "install",
        extensions: "none",
        yes: true,
        json: true,
        dryRun: false,
        enableGlass: false,
      }).ok,
    ).toBe(false);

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

  test("formats version headers, option hints, status lines, plan previews, and next steps", () => {
    expect(formatVersionHeader(STABLE_INFO, makeStatuses([]))).toBe(
      "Fluctus 0.3.1 · stable · 0/5 installed",
    );
    expect(
      formatVersionHeader(
        STABLE_INFO,
        makeStatuses(["dock", "glass"], {
          versions: { dock: "0.3.1", glass: "0.3.1" },
        }),
      ),
    ).toBe("Fluctus 0.3.1 · stable · 2/5: Dock, Glass");
    expect(
      formatVersionHeader(
        STABLE_INFO,
        makeStatuses(["dock", "battery", "updater", "media", "glass"], {
          versions: { dock: "0.3.0" },
        }),
      ),
    ).toBe("Fluctus 0.3.1 · stable · 5/5 installed (from 0.3.0)");

    const devInfo: WizardVersionInfo = {
      ...STABLE_INFO,
      branch: "feat/demo",
      tag: "",
      dirty: true,
      movable: false,
    };
    expect(formatVersionHeader(devInfo, makeStatuses([]))).toBe(
      "Fluctus 0.3.1 (feat/demo) · 0/5 installed",
    );

    const outdatedDock = makeStatuses(["dock"], {
      versions: { dock: "0.3.0" },
    }).find((s) => s.id === "dock");
    expect(outdatedDock).toBeDefined();
    if (outdatedDock) {
      expect(formatManageOptionHint(outdatedDock, false, "0.3.1")).toContain(
        "0.3.0 -> 0.3.1",
      );
    }

    const statusLines = formatStatusLines(
      makeStatuses(["dock"], { versions: { dock: "0.3.0" } }),
      "0.3.1",
    );
    expect(statusLines[0]).toContain("0.3.0 -> 0.3.1 available");

    const notBuildableGlass = makeStatuses([], { glassBuildable: false }).find(
      (s) => s.id === "glass",
    );
    expect(notBuildableGlass).toBeDefined();
    if (notBuildableGlass) {
      expect(formatManageOptionHint(notBuildableGlass, true)).toContain(
        "missing KWin dev files",
      );
    }

    const plan = planManageChanges(makeStatuses(["dock", "updater"]), [
      "dock",
      "glass",
    ]);
    expect(
      formatActionPlanLines(
        "manage",
        plan.desired,
        {
          enableGlass: true,
          channel: "stable",
          followChannel: true,
          latestRelease: "v0.3.1",
        },
        plan,
      ),
    ).toEqual([
      {
        kind: "update",
        prefix: "~ Version",
        text: "stable channel (latest release v0.3.1)",
      },
      { kind: "install", prefix: "+ Install", text: "Glass" },
      { kind: "detail", prefix: "* Enable", text: "Fluctus Glass in KWin" },
      { kind: "remove", prefix: "- Remove", text: "Updater" },
    ]);
    expect(confirmPromptCopy("manage", plan)).toEqual({
      message: "Apply these changes?",
      active: "Apply",
    });

    expect(
      formatNextSteps(["dock", "glass"], [], false, ["battery"], "0.3.1"),
    ).toHaveLength(4);
    expect(formatNextSteps(["dock", "glass"], [], true)).toHaveLength(2);
    expect(formatNextSteps([], ["glass"], false)).toHaveLength(1);
  });
});
