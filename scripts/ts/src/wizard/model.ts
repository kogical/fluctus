// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Extension install-state inspection, version/channel awareness, desired-state
// diffing, command planning, and CLI flag validation for `just wizard`.
// Reuses `lib/components.ts`, `lib/paths.ts`, `install/channel.ts`, and
// `release/version.ts`.
import { existsSync, readFileSync } from "node:fs";
import path from "node:path";

import {
  type Channel,
  CHANNELS,
  inspectCheckout,
  isChannel,
  savedChannel,
} from "../install/channel.ts";
import { legacyManifest } from "../install/dock-migrate.ts";
import {
  type ComponentName,
  isApplet,
  isComponent,
  NAMES,
} from "../lib/components.ts";
import { buildDir, stateDir } from "../lib/paths.ts";
import { checkoutVersion } from "../release/version.ts";

export type WizardAction =
  "manage" | "install" | "update" | "uninstall" | "status" | "doctor";

export type MenuAction = "manage" | "update" | "channel" | "doctor";

export const VALID_ACTIONS: readonly WizardAction[] = [
  "manage",
  "install",
  "update",
  "uninstall",
  "status",
  "doctor",
];

export const EXTENSION_NAMES: Record<ComponentName, string> = {
  dock: "Fluctus Dock",
  battery: "Fluctus Battery",
  updater: "Fluctus Updater",
  media: "Fluctus Media",
  glass: "Fluctus Glass",
  particles: "Fluctus Particles",
};

export const EXTENSION_SHORT_NAMES: Record<ComponentName, string> = {
  dock: "Dock",
  battery: "Battery",
  updater: "Updater",
  media: "Media",
  glass: "Glass",
  particles: "Particles",
};

export const EXTENSION_DESCRIPTIONS: Record<ComponentName, string> = {
  dock: "Panel task manager",
  battery: "Battery & device widget",
  updater: "Arch & Flatpak updates",
  media: "Now playing media widget",
  glass: "KWin Liquid Glass effect",
  particles: "KWin desktop particles (Snow) effect",
};

export function isWizardAction(value: string): value is WizardAction {
  return VALID_ACTIONS.some((action) => action === value);
}

export interface ExtensionStatus {
  id: ComponentName;
  installed: boolean;
  installedVersion?: string | undefined;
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

export interface WizardVersionInfo {
  checkoutVersion: string;
  channel: Channel;
  latestRelease: string | undefined;
  branch: string;
  tag: string;
  dirty: boolean;
  movable: boolean;
}

export function resolveWizardPaths(): WizardPaths {
  return {
    stateDir: stateDir(),
    buildDir: buildDir(),
    legacyDockManifest: legacyManifest(),
  };
}

export async function detectVersionInfo(): Promise<WizardVersionInfo> {
  const [version, channel, pos] = await Promise.all([
    checkoutVersion(),
    savedChannel(),
    inspectCheckout(),
  ]);
  return {
    checkoutVersion: version,
    channel,
    latestRelease: pos.latestRelease,
    branch: pos.branch,
    tag: pos.tag,
    dirty: pos.dirty,
    movable: pos.movable,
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

function readInstalledVersion(
  stateRoot: string,
  id: ComponentName,
): string | undefined {
  const versionPath = path.join(stateRoot, `${id}.version`);
  if (!existsSync(versionPath)) return undefined;
  const text = readFileSync(versionPath, "utf8").trim();
  return text.length > 0 ? text : undefined;
}

export function detectExtensionStatus(paths: WizardPaths): ExtensionStatus[] {
  const glassBuildable = detectGlassConfigured(paths.buildDir);
  return NAMES.map((id) => {
    const manifestPath = path.join(paths.stateDir, `${id}.manifest`);
    const legacyInstalled =
      id === "dock" && existsSync(paths.legacyDockManifest);
    const installed = existsSync(manifestPath) || legacyInstalled;
    return {
      id,
      installed,
      installedVersion: installed
        ? readInstalledVersion(paths.stateDir, id)
        : undefined,
      legacyInstalled,
      buildable: id === "glass" || id === "particles" ? glassBuildable : true,
      manifestPath,
    };
  });
}

/** Installed extensions whose recorded version differs from `currentVersion`. */
export function outdatedExtensions(
  statuses: readonly ExtensionStatus[],
  currentVersion: string,
): ExtensionStatus[] {
  return statuses.filter(
    (s) =>
      s.installed &&
      s.installedVersion !== undefined &&
      s.installedVersion !== currentVersion,
  );
}

export interface ManagePlan {
  desired: ComponentName[];
  toInstall: ComponentName[];
  toUninstall: ComponentName[];
  toUpdate: ComponentName[];
  kept: ComponentName[];
}

/**
 * Computes the diff between currently installed extensions and the user's
 * desired checked set, preserving canonical `NAMES` order.
 */
export function planManageChanges(
  statuses: readonly ExtensionStatus[],
  desired: readonly ComponentName[],
  toUpdate: readonly ComponentName[] = [],
): ManagePlan {
  const desiredSet = new Set<ComponentName>(desired);
  const installedSet = new Set<ComponentName>(
    statuses.filter((s) => s.installed).map((s) => s.id),
  );
  const updateSet = new Set<ComponentName>(toUpdate);

  return {
    desired: NAMES.filter((id) => desiredSet.has(id)),
    toInstall: NAMES.filter(
      (id) => desiredSet.has(id) && !installedSet.has(id),
    ),
    toUninstall: NAMES.filter(
      (id) => installedSet.has(id) && !desiredSet.has(id),
    ),
    toUpdate: NAMES.filter(
      (id) => installedSet.has(id) && desiredSet.has(id) && updateSet.has(id),
    ),
    kept: NAMES.filter((id) => installedSet.has(id) && desiredSet.has(id)),
  };
}

export interface PlannedCommand {
  args: readonly string[];
  label: string;
}

export interface PlanOptions {
  restartPlasmashell?: boolean | undefined;
  enableGlass?: boolean | undefined;
  channel?: Channel | undefined;
  followChannel?: boolean | undefined;
  latestRelease?: string | undefined;
}

function channelFollowCommand(
  options: PlanOptions,
): PlannedCommand | undefined {
  if (!options.followChannel || !options.channel) return undefined;
  return {
    args: [
      "bun",
      "scripts/ts/src/install/channel.ts",
      "follow",
      options.channel,
    ],
    label: `follow ${options.channel} channel`,
  };
}

export function buildManageCommands(
  plan: ManagePlan,
  options: PlanOptions = {},
): PlannedCommand[] {
  const commands: PlannedCommand[] = [];
  const installCli = "scripts/ts/src/install/cli.ts";

  // Before following: an older release can't uninstall an extension it doesn't know.
  if (plan.toUninstall.length > 0) {
    commands.push({
      args: ["bun", installCli, "uninstall", ...plan.toUninstall],
      label: `uninstall ${plan.toUninstall.join(", ")}`,
    });
  }

  if (plan.toInstall.length > 0 || plan.toUpdate.length > 0) {
    const followCmd = channelFollowCommand(options);
    if (followCmd) commands.push(followCmd);
  }

  if (plan.toInstall.length > 0) {
    commands.push({
      args: ["bun", installCli, "install", ...plan.toInstall],
      label: `install ${plan.toInstall.join(", ")}`,
    });
    if (options.enableGlass && plan.toInstall.includes("glass")) {
      commands.push({
        args: ["just", "glass", "enable"],
        label: "just glass enable",
      });
    }
  }

  if (plan.toUpdate.length > 0) {
    const restart = options.restartPlasmashell ? "yes" : "no";
    commands.push({
      args: [
        "bun",
        installCli,
        "update",
        ...plan.toUpdate,
        `restart=${restart}`,
      ],
      label: `update ${plan.toUpdate.join(", ")} (restart=${restart})`,
    });
  }

  return commands;
}

/**
 * Plans commands for manage, install, update, uninstall, or doctor.
 * Routes mutations through `scripts/ts/src/install/cli.ts` (the exact backend
 * used by `just install` / `just update` / `just uninstall`) so old mapped
 * plugins are always unlinked first, targets build in one CMake pass, and
 * `plasmashell` restarts at most once. When `followChannel` is set, runs
 * `channel.ts follow <channel>` before building so the build/install uses the
 * newly checked-out version; replan what comes after it with `planAfterFollow`.
 */
export function buildWizardCommands(
  action: WizardAction,
  extensions: readonly ComponentName[],
  options: PlanOptions = {},
  statuses: readonly ExtensionStatus[] = [],
  managePlanOverride?: ManagePlan,
): PlannedCommand[] {
  if (action === "doctor") {
    return [{ args: ["just", "doctor"], label: "just doctor" }];
  }
  if (action === "status") {
    return [];
  }
  if (action === "manage") {
    return buildManageCommands(
      managePlanOverride ?? planManageChanges(statuses, extensions),
      options,
    );
  }
  if (extensions.length === 0) {
    return [];
  }

  const installCli = "scripts/ts/src/install/cli.ts";
  if (action === "install") {
    const commands: PlannedCommand[] = [];
    const followCmd = channelFollowCommand(options);
    if (followCmd) commands.push(followCmd);
    commands.push({
      args: ["bun", installCli, "install", ...extensions],
      label: `install ${extensions.join(", ")}`,
    });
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

  const commands: PlannedCommand[] = [];
  const followCmd = channelFollowCommand(options);
  if (followCmd) commands.push(followCmd);
  const restart = options.restartPlasmashell ? "yes" : "no";
  commands.push({
    args: ["bun", installCli, "update", ...extensions, `restart=${restart}`],
    label: `update ${extensions.join(", ")} (restart=${restart})`,
  });
  return commands;
}

/** Extensions the checkout at `root` doesn't ship, such as ones newer than the release it is on. */
export function missingExtensions(
  root: string,
  ids: readonly ComponentName[],
): ComponentName[] {
  return ids.filter((id) => !existsSync(path.join(root, "extensions", id)));
}

/**
 * Plans what is left to run once `channel.ts follow` has moved the checkout,
 * leaving out the `missing` extensions: the checked-out `install/cli.ts`
 * rejects names it doesn't know.
 */
export function planAfterFollow(
  action: WizardAction,
  extensions: readonly ComponentName[],
  options: PlanOptions,
  missing: readonly ComponentName[],
  managePlan?: ManagePlan,
): PlannedCommand[] {
  const shipped = (ids: readonly ComponentName[]): ComponentName[] =>
    ids.filter((id) => !missing.includes(id));
  return buildWizardCommands(
    action,
    shipped(extensions),
    { ...options, followChannel: false },
    [],
    managePlan && {
      ...managePlan,
      toInstall: shipped(managePlan.toInstall),
      toUninstall: [],
      toUpdate: shipped(managePlan.toUpdate),
    },
  );
}

/**
 * The output of the first build step that failed, when it is above the last `tail` lines. Ninja
 * lets the steps already running finish, so their output can push the real error out of view.
 */
export function buildFailureExcerpt(
  lines: readonly string[],
  tail: number,
  maxLines = 30,
): string[] {
  const start = lines.findIndex((line) => line.startsWith("FAILED: "));
  const failed = lines[start];
  if (failed === undefined || start >= lines.length - tail) return [];
  // The line after FAILED: is the whole command, often thousands of characters.
  const rest = lines.slice(start + 2);
  const end = rest.findIndex((line) =>
    /^(\[\d+\/\d+\] |FAILED: |ninja: )/.test(line),
  );
  const output = end === -1 ? rest : rest.slice(0, end);
  // One mistake can cause many errors, and the first is the one to read.
  const firstError = output.findIndex((line) =>
    /\berror(\[\w+\])?: /.test(line),
  );
  return [
    failed,
    ...(firstError === -1
      ? output.slice(-maxLines)
      : output.slice(firstError, firstError + maxLines)),
  ];
}

export interface RawWizardFlags {
  action?: string | undefined;
  extensions?: string | undefined;
  channel?: string | undefined;
  yes: boolean;
  json: boolean;
  dryRun: boolean;
  restart?: boolean | undefined;
  enableGlass: boolean;
}

export interface ResolvedWizardFlags {
  action?: WizardAction;
  extensions?: ComponentName[];
  channel?: Channel;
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

  if (input.channel !== undefined) {
    if (!isChannel(input.channel)) {
      return {
        ok: false,
        error: `invalid --channel "${input.channel}" (expected ${CHANNELS.join(", ")})`,
      };
    }
    if (
      value.action === "uninstall" ||
      value.action === "status" ||
      value.action === "doctor"
    ) {
      return {
        ok: false,
        error: `--channel does not apply to --action ${value.action}`,
      };
    }
    value.channel = input.channel;
  }

  const needsExtensions =
    value.action === "manage" ||
    value.action === "install" ||
    value.action === "update" ||
    value.action === "uninstall";

  if (input.extensions !== undefined) {
    const trimmed = input.extensions.trim();
    if (
      value.action === "manage" &&
      (trimmed.length === 0 || trimmed.toLowerCase() === "none")
    ) {
      value.extensions = [];
    } else {
      const raw = trimmed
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
    }
  } else if (input.json && needsExtensions) {
    return {
      ok: false,
      error: `missing required flag --extensions (${NAMES.join(",")}${value.action === "manage" ? "|none" : ""}) in --json mode`,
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
  currentVersion?: string,
): string[] {
  return NAMES.map((id) => {
    const status = statuses.find((s) => s.id === id);
    let state: string;
    if (status?.installed) {
      if (status.legacyInstalled) {
        state = "installed (legacy id)";
      } else if (status.installedVersion) {
        const outdated =
          currentVersion !== undefined &&
          status.installedVersion !== currentVersion;
        state = outdated
          ? `installed (${status.installedVersion} -> ${currentVersion} available)`
          : `installed (${status.installedVersion})`;
      } else {
        state = "installed";
      }
    } else if (status?.buildable === false) {
      state = "unavailable (missing KWin)";
    } else {
      state = "not installed";
    }
    return `  ${id.padEnd(8)} ${state}`;
  });
}

function checkoutSourceLabel(info: WizardVersionInfo): string {
  if (info.movable) return `${info.channel} channel`;
  if (info.branch) return info.branch;
  if (info.tag) return info.tag;
  return "local";
}

/** Compact header shown at the top of the interactive wizard. */
export function formatVersionHeader(
  info: WizardVersionInfo,
  statuses: readonly ExtensionStatus[],
): string {
  const installed = statuses.filter((s) => s.installed);
  const base = info.movable
    ? `Fluctus ${info.checkoutVersion} · ${info.channel}`
    : `Fluctus ${info.checkoutVersion} (${checkoutSourceLabel(info)})`;

  if (installed.length === 0) {
    return `${base} · 0/${statuses.length} installed`;
  }

  const outdated = outdatedExtensions(statuses, info.checkoutVersion);
  if (outdated.length > 0) {
    const oldVersions = [
      ...new Set(
        outdated
          .map((s) => s.installedVersion)
          .filter((v): v is string => v !== undefined),
      ),
    ];
    return `${base} · ${installed.length}/${statuses.length} installed (from ${oldVersions.join(", ")})`;
  }

  if (installed.length === statuses.length) {
    return `${base} · ${installed.length}/${statuses.length} installed`;
  }

  const shortList = installed
    .map((s) => EXTENSION_SHORT_NAMES[s.id])
    .join(", ");
  return `${base} · ${installed.length}/${statuses.length}: ${shortList}`;
}

export function formatManageOptionHint(
  status: ExtensionStatus,
  firstTime: boolean,
  currentVersion?: string,
): string {
  const desc = EXTENSION_DESCRIPTIONS[status.id];
  if (!status.installed && !status.buildable) {
    return `${desc} · missing KWin dev files`;
  }
  if (firstTime) {
    return desc;
  }
  if (status.installed) {
    if (status.legacyInstalled) return `${desc} · installed (legacy id)`;
    if (status.installedVersion) {
      if (currentVersion && status.installedVersion !== currentVersion) {
        return `${desc} · ${status.installedVersion} -> ${currentVersion}`;
      }
      return `${desc} · installed (${status.installedVersion})`;
    }
    return `${desc} · installed`;
  }
  return `${desc} · not installed`;
}

export type PlanLineKind = "install" | "remove" | "update" | "detail";

export interface PlanSummaryLine {
  kind: PlanLineKind;
  prefix: string;
  text: string;
}

function joinShortNames(ids: readonly ComponentName[]): string {
  return ids.map((id) => EXTENSION_SHORT_NAMES[id]).join(", ");
}

function formatVersionPlanLine(
  options: PlanOptions,
): PlanSummaryLine | undefined {
  if (!options.followChannel || !options.channel) return undefined;
  const text =
    options.channel === "stable"
      ? options.latestRelease
        ? `stable channel (latest release ${options.latestRelease})`
        : "stable channel (latest release)"
      : "main channel (latest commits)";
  return { kind: "update", prefix: "~ Version", text };
}

/** Human-readable preview of what the wizard is about to run. */
export function formatActionPlanLines(
  action: WizardAction,
  extensions: readonly ComponentName[],
  options: PlanOptions = {},
  managePlan?: ManagePlan,
): PlanSummaryLine[] {
  const lines: PlanSummaryLine[] = [];
  const versionLine = formatVersionPlanLine(options);

  if (action === "manage" && managePlan) {
    if (
      (managePlan.toInstall.length > 0 || managePlan.toUpdate.length > 0) &&
      versionLine
    ) {
      lines.push(versionLine);
    }
    if (managePlan.toInstall.length > 0) {
      lines.push({
        kind: "install",
        prefix: "+ Install",
        text: joinShortNames(managePlan.toInstall),
      });
      if (options.enableGlass && managePlan.toInstall.includes("glass")) {
        lines.push({
          kind: "detail",
          prefix: "* Enable",
          text: "Fluctus Glass in KWin",
        });
      }
    }
    if (managePlan.toUpdate.length > 0) {
      lines.push({
        kind: "update",
        prefix: "~ Update",
        text: joinShortNames(managePlan.toUpdate),
      });
      if (options.restartPlasmashell && managePlan.toUpdate.some(isApplet)) {
        lines.push({
          kind: "detail",
          prefix: "* Restart",
          text: "plasmashell once afterwards",
        });
      }
    }
    if (managePlan.toUninstall.length > 0) {
      lines.push({
        kind: "remove",
        prefix: "- Remove",
        text: joinShortNames(managePlan.toUninstall),
      });
    }
    return lines;
  }

  if (action === "install" && extensions.length > 0) {
    if (versionLine) lines.push(versionLine);
    lines.push({
      kind: "install",
      prefix: "+ Install",
      text: joinShortNames(extensions),
    });
    if (options.enableGlass && extensions.includes("glass")) {
      lines.push({
        kind: "detail",
        prefix: "* Enable",
        text: "Fluctus Glass in KWin",
      });
    }
    return lines;
  }

  if (action === "uninstall" && extensions.length > 0) {
    lines.push({
      kind: "remove",
      prefix: "- Remove",
      text: joinShortNames(extensions),
    });
    return lines;
  }

  if (action === "update" && extensions.length > 0) {
    if (versionLine) lines.push(versionLine);
    lines.push({
      kind: "update",
      prefix: "~ Update",
      text: joinShortNames(extensions),
    });
    if (options.restartPlasmashell && extensions.some(isApplet)) {
      lines.push({
        kind: "detail",
        prefix: "* Restart",
        text: "plasmashell once afterwards",
      });
    }
  }

  return lines;
}

export function confirmPromptCopy(
  action: WizardAction,
  managePlan?: ManagePlan,
): { message: string; active: string } {
  if (action === "manage" && managePlan) {
    if (
      managePlan.toInstall.length > 0 &&
      managePlan.toUninstall.length === 0 &&
      managePlan.toUpdate.length === 0
    ) {
      return { message: "Install these extensions?", active: "Install" };
    }
    if (
      managePlan.toUninstall.length > 0 &&
      managePlan.toInstall.length === 0 &&
      managePlan.toUpdate.length === 0
    ) {
      return { message: "Remove these extensions?", active: "Remove" };
    }
    return { message: "Apply these changes?", active: "Apply" };
  }
  if (action === "install") {
    return { message: "Install these extensions?", active: "Install" };
  }
  if (action === "uninstall") {
    return { message: "Remove these extensions?", active: "Remove" };
  }
  if (action === "update") {
    return { message: "Update these extensions?", active: "Update" };
  }
  return { message: "Proceed?", active: "Run" };
}

/** Helpful post-run tips tailored to what was just installed or updated. */
export function formatNextSteps(
  installedNow: readonly ComponentName[],
  updatedNow: readonly ComponentName[],
  enableGlass: boolean,
  keptOutdated: readonly ComponentName[] = [],
  currentVersion?: string,
): string[] {
  const notes: string[] = [];

  if (installedNow.some(isApplet)) {
    notes.push(
      "Add widgets to your panel: right-click a panel -> Add Widgets... -> search for Fluctus.",
    );
  }

  const touchedGlass =
    installedNow.includes("glass") || updatedNow.includes("glass");
  if (touchedGlass) {
    notes.push(
      "Fluctus Glass: log out and back in for KWin to load the new build (or test with `just glass nested`).",
    );
  }

  if (installedNow.includes("glass") && !enableGlass) {
    notes.push(
      "Enable Fluctus Glass later with `just glass enable` (or in System Settings -> Desktop Effects).",
    );
  }

  if (keptOutdated.length > 0 && currentVersion) {
    notes.push(
      `Older versions still installed (${joinShortNames(keptOutdated)}): run "Update installed" to bring everything to ${currentVersion}.`,
    );
  }

  return notes;
}
