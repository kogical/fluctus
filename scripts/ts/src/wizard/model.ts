// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Extension install-state inspection, command planning, and CLI flag validation
// for `just wizard`. Reuses `lib/components.ts` and `lib/paths.ts`.
import { existsSync, readFileSync } from "node:fs";
import path from "node:path";

import { legacyManifest } from "../install/dock-migrate.ts";
import { type ComponentName, isComponent, NAMES } from "../lib/components.ts";
import { buildDir, stateDir } from "../lib/paths.ts";

export type WizardAction =
  "install" | "update" | "uninstall" | "status" | "doctor";

export const VALID_ACTIONS: readonly WizardAction[] = [
  "install",
  "update",
  "uninstall",
  "status",
  "doctor",
];

export const EXTENSION_DESCRIPTIONS: Record<ComponentName, string> = {
  dock: "Plasma task manager applet",
  battery: "Adaptive Liquid Glass battery applet",
  updater: "System update widget",
  media: "Now playing MPRIS widget",
  glass: "KWin Liquid Glass effect",
};

export function isWizardAction(value: string): value is WizardAction {
  return VALID_ACTIONS.some((action) => action === value);
}

export interface ExtensionStatus {
  id: ComponentName;
  installed: boolean;
  legacyInstalled: boolean;
  /** True when CMake has not been configured yet or reports KWin support for glass. */
  buildable: boolean;
  manifestPath: string;
}

export interface WizardPaths {
  stateDir: string;
  buildDir: string;
  legacyDockManifest: string;
}

export function resolveWizardPaths(): WizardPaths {
  return {
    stateDir: stateDir(),
    buildDir: buildDir(),
    legacyDockManifest: legacyManifest(),
  };
}

export function detectGlassConfigured(cmakeBuildDir: string): boolean {
  const cachePath = path.join(cmakeBuildDir, "CMakeCache.txt");
  if (!existsSync(cachePath)) {
    // Not configured yet: let the user select glass so CMake can configure it.
    return true;
  }
  return /^FLUCTUS_GLASS_KWIN_VERSION:/m.test(readFileSync(cachePath, "utf8"));
}

export function detectExtensionStatus(paths: WizardPaths): ExtensionStatus[] {
  const glassBuildable = detectGlassConfigured(paths.buildDir);
  return NAMES.map((id) => {
    const manifestPath = path.join(paths.stateDir, `${id}.manifest`);
    const legacyInstalled =
      id === "dock" && existsSync(paths.legacyDockManifest);
    return {
      id,
      installed: existsSync(manifestPath) || legacyInstalled,
      legacyInstalled,
      buildable: id === "glass" ? glassBuildable : true,
      manifestPath,
    };
  });
}

export interface PlannedCommand {
  args: readonly string[];
  label: string;
}

export interface PlanOptions {
  restartPlasmashell?: boolean | undefined;
  enableGlass?: boolean | undefined;
}

/**
 * Plans commands for install, update, uninstall, or doctor.
 * Routes mutations through `scripts/ts/src/install/cli.ts` (the exact backend
 * used by `just install` / `just update` / `just uninstall`) so old mapped
 * plugins are always unlinked first, targets build in one CMake pass, and
 * `plasmashell` restarts at most once.
 */
export function buildWizardCommands(
  action: WizardAction,
  extensions: readonly ComponentName[],
  options: PlanOptions = {},
): PlannedCommand[] {
  if (action === "doctor") {
    return [{ args: ["just", "doctor"], label: "just doctor" }];
  }
  if (action === "status" || extensions.length === 0) {
    return [];
  }

  const installCli = "scripts/ts/src/install/cli.ts";
  if (action === "install") {
    const commands: PlannedCommand[] = [
      {
        args: ["bun", installCli, "install", ...extensions],
        label: `install ${extensions.join(", ")}`,
      },
    ];
    if (options.enableGlass && extensions.includes("glass")) {
      commands.push({
        args: ["just", "glass", "enable"],
        label: "just glass enable",
      });
    }
    return commands;
  }

  if (action === "uninstall") {
    return [
      {
        args: ["bun", installCli, "uninstall", ...extensions],
        label: `uninstall ${extensions.join(", ")}`,
      },
    ];
  }

  const restart = options.restartPlasmashell ? "yes" : "no";
  return [
    {
      args: ["bun", installCli, "update", ...extensions, `restart=${restart}`],
      label: `update ${extensions.join(", ")} (restart=${restart})`,
    },
  ];
}

export interface RawWizardFlags {
  action?: string | undefined;
  extensions?: string | undefined;
  yes: boolean;
  json: boolean;
  dryRun: boolean;
  restart?: boolean | undefined;
  enableGlass: boolean;
}

export interface ResolvedWizardFlags {
  action?: WizardAction;
  extensions?: ComponentName[];
  confirmed?: boolean;
  restartPlasmashell?: boolean;
  enableGlass: boolean;
  dryRun: boolean;
  json: boolean;
}

export function resolveWizardArgs(
  input: RawWizardFlags,
): { ok: true; value: ResolvedWizardFlags } | { ok: false; error: string } {
  const value: ResolvedWizardFlags = {
    enableGlass: input.enableGlass,
    dryRun: input.dryRun,
    json: input.json,
  };

  if (input.restart !== undefined) {
    value.restartPlasmashell = input.restart;
  }

  if (input.action !== undefined) {
    if (!isWizardAction(input.action)) {
      return {
        ok: false,
        error: `invalid --action "${input.action}" (expected ${VALID_ACTIONS.join(", ")})`,
      };
    }
    value.action = input.action;
  } else if (input.json) {
    return {
      ok: false,
      error: `missing required flag --action (${VALID_ACTIONS.join("|")}) in --json mode`,
    };
  }

  const needsExtensions =
    value.action === "install" ||
    value.action === "update" ||
    value.action === "uninstall";

  if (input.extensions !== undefined) {
    const raw = input.extensions
      .split(",")
      .map((item) => item.trim())
      .filter((item) => item.length > 0);
    if (raw.length === 0) {
      return {
        ok: false,
        error: "--extensions must name at least one extension",
      };
    }
    const parsed: ComponentName[] = [];
    for (const item of raw) {
      if (!isComponent(item)) {
        return {
          ok: false,
          error: `unknown extension "${item}" (expected one of: ${NAMES.join(", ")})`,
        };
      }
      if (!parsed.includes(item)) parsed.push(item);
    }
    value.extensions = parsed;
  } else if (input.json && needsExtensions) {
    return {
      ok: false,
      error: `missing required flag --extensions (${NAMES.join(",")}) in --json mode`,
    };
  }

  if (input.yes) {
    value.confirmed = true;
  } else if (input.json && needsExtensions && !input.dryRun) {
    return {
      ok: false,
      error:
        "missing required flag --yes in --json mode (use --dry-run to preview without executing)",
    };
  }

  return { ok: true, value };
}

export function formatStatusLines(
  statuses: readonly ExtensionStatus[],
): string[] {
  return NAMES.map((id) => {
    const status = statuses.find((s) => s.id === id);
    const state = status?.installed
      ? status.legacyInstalled
        ? "installed (legacy id)"
        : "installed"
      : status?.buildable === false
        ? "unavailable (missing KWin)"
        : "not installed";
    return `  ${id.padEnd(8)} ${state}`;
  });
}
