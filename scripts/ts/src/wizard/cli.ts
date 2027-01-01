#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Interactive extension manager and setup wizard for Fluctus.
//
//   cli.ts [--action manage|install|update|uninstall|status|doctor]
//          [--extensions dock,battery,updater,media,glass,particles|none]
//          [--channel stable|main] [--restart|--no-restart]
//          [--enable-glass] [--dry-run] [--yes] [--json] [--static] [--plain] [--boring] [--help]
import { existsSync, mkdirSync } from "node:fs";
import path from "node:path";
import { parseArgs } from "node:util";

import {
  BRAND_RGB,
  type ColorMode,
  confirm,
  createHero,
  type HeroBreathHandle,
  isCancel,
  multiselect,
  paint,
  type PromptOption,
  resolveColorMode,
  runWithLogViewport,
  select,
} from "@kogical/kit";

import { type Channel, saveChannel } from "../install/channel.ts";
import { writable } from "../install/manifest.ts";
import { have, linuxOnly, need, ROOT, usage } from "../lib/cli.ts";
import { type ComponentName, isApplet, NAMES } from "../lib/components.ts";
import { prefix } from "../lib/paths.ts";
import { checkoutVersion } from "../release/version.ts";
import { buildInstallDepsCommand, checkWizardDependencies } from "./deps.ts";
import {
  buildFailureExcerpt,
  buildWizardCommands,
  confirmPromptCopy,
  detectExtensionStatus,
  detectVersionInfo,
  EXTENSION_DESCRIPTIONS,
  EXTENSION_SHORT_NAMES,
  formatActionPlanLines,
  formatManageOptionHint,
  formatNextSteps,
  formatStatusLines,
  formatVersionHeader,
  type ManagePlan,
  type MenuAction,
  missingExtensions,
  outdatedExtensions,
  type PlannedCommand,
  type PlanOptions,
  planAfterFollow,
  type PlanSummaryLine,
  planManageChanges,
  resolveWizardArgs,
  resolveWizardPaths,
  type WizardAction,
} from "./model.ts";

function writeJson(payload: unknown): void {
  process.stdout.write(`${JSON.stringify(payload)}\n`);
}

function ensureSudoCached(stopHero: () => void): boolean {
  if (writable(prefix())) return true;
  const check = Bun.spawnSync(["sudo", "-n", "true"], {
    stdin: "ignore",
    stdout: "ignore",
    stderr: "ignore",
  });
  if (check.exitCode === 0) return true;
  stopHero();
  const prompt = Bun.spawnSync(["sudo", "-v"], {
    stdin: "inherit",
    stdout: "inherit",
    stderr: "inherit",
  });
  return prompt.exitCode === 0;
}

const ERROR_TAIL_LINES = 25;

async function runCommands(
  commands: readonly PlannedCommand[],
  color: ColorMode | "auto",
  collapseOnSuccess: boolean,
): Promise<number> {
  for (const cmd of commands) {
    const result = await runWithLogViewport({
      command: cmd.args,
      label: cmd.label,
      cwd: ROOT,
      maxLines: 6,
      maxHistory: 2000,
      errorTailLines: ERROR_TAIL_LINES,
      collapseOnSuccess,
      indent: "  ",
      color,
    });
    if (result.exitCode !== 0) {
      const excerpt = buildFailureExcerpt(result.lines, ERROR_TAIL_LINES);
      if (excerpt.length > 0) {
        process.stdout.write(
          `\n  The step that failed:\n${excerpt.map((line) => `    ${line}\n`).join("")}\n`,
        );
      }
      return result.exitCode;
    }
  }
  return 0;
}

/**
 * Ensures `<component>.version` is recorded after a successful install/update,
 * including when checking out an older release tag whose `install/cli.ts` did
 * not write `.version` files yet.
 */
async function recordInstalledVersions(
  stateRoot: string,
  ids: readonly ComponentName[],
): Promise<string | undefined> {
  if (ids.length === 0) return undefined;
  const version = await checkoutVersion();
  mkdirSync(stateRoot, { recursive: true });
  for (const id of ids) {
    if (existsSync(path.join(stateRoot, `${id}.manifest`))) {
      await Bun.write(path.join(stateRoot, `${id}.version`), `${version}\n`);
    }
  }
  return version;
}

function printPlanPreview(
  lines: readonly PlanSummaryLine[],
  resolvedColor: ColorMode,
): void {
  if (lines.length === 0) return;
  const rail = paint("│", BRAND_RGB.line, resolvedColor);
  for (const line of lines) {
    const prefixRgb =
      line.kind === "install"
        ? BRAND_RGB.detent
        : line.kind === "remove"
          ? BRAND_RGB.inkMuted
          : BRAND_RGB.cobalt;
    const prefixText = paint(line.prefix.padEnd(11), prefixRgb, resolvedColor);
    const bodyText = paint(line.text, BRAND_RGB.ink, resolvedColor);
    process.stdout.write(`  ${rail}  ${prefixText}${bodyText}\n`);
  }
}

async function ensureBuildDepsInteractive(
  color: ColorMode | "auto",
  resolvedColor: ColorMode,
  dryRun: boolean,
  stopHero: () => void,
): Promise<{ ok: true } | { ok: false; exitCode: number }> {
  let deps = checkWizardDependencies();
  if (deps.ok) return { ok: true };

  if (!deps.hasPacman) {
    stopHero();
    const hintBlock = deps.manualInstallHint
      ? `\n  Suggested command:\n    ${deps.manualInstallHint}\n`
      : "";
    process.stderr.write(
      `\n  Missing required build dependencies:\n${deps.missingLabels.map((label) => `    - ${label}`).join("\n")}\n${hintBlock}\n  Automatic installation only supports pacman (Arch-based distros). Install them manually and re-run \`just wizard\`.\n\n`,
    );
    return { ok: false, exitCode: 1 };
  }

  const installCmd = buildInstallDepsCommand(deps.missingPacmanPackages);
  const installLabel = installCmd.join(" ");
  process.stdout.write(
    `  ${paint("Missing build dependencies:", BRAND_RGB.ink, resolvedColor)} ${paint(deps.missingLabels.join(", "), BRAND_RGB.inkMuted, resolvedColor)}\n` +
      `  ${paint(`Command: ${installLabel}`, BRAND_RGB.inkMuted, resolvedColor)}\n\n`,
  );

  const proceed = await confirm({
    message: "Install missing build dependencies with pacman now?",
    indent: "  ",
    color,
    initialValue: true,
    active: "Install",
    inactive: "Cancel",
  });
  if (isCancel(proceed) || !proceed) return { ok: false, exitCode: 130 };

  if (dryRun) {
    stopHero();
    process.stdout.write(
      `\n  Dry run (not executed):\n    ${installLabel}\n\n`,
    );
    return { ok: false, exitCode: 0 };
  }

  // Stop the breathing overlay and run pacman with inherited stdio so
  // sudo and pacman provider/conflict prompts stay interactive.
  stopHero();
  const pacmanRes = Bun.spawnSync(installCmd, {
    cwd: ROOT,
    stdin: "inherit",
    stdout: "inherit",
    stderr: "inherit",
  });
  if (pacmanRes.exitCode !== 0) {
    return { ok: false, exitCode: pacmanRes.exitCode ?? 1 };
  }

  deps = checkWizardDependencies();
  if (!deps.ok) {
    process.stderr.write(
      `\n  Still missing required build dependencies: ${deps.missingLabels.join(", ")}\n\n`,
    );
    return { ok: false, exitCode: 1 };
  }
  return { ok: true };
}

async function runWizard(): Promise<number> {
  const rawArgs = Bun.argv.slice(2);
  let values: {
    help: boolean;
    action?: string | undefined;
    extensions?: string | undefined;
    components?: string | undefined;
    channel?: string | undefined;
    restart: boolean;
    "no-restart": boolean;
    "enable-glass": boolean;
    "dry-run": boolean;
    yes: boolean;
    json: boolean;
    static: boolean;
    plain: boolean;
    boring: boolean;
  };
  try {
    const parsedArgs = parseArgs({
      args: rawArgs,
      options: {
        help: { type: "boolean", short: "h", default: false },
        action: { type: "string" },
        extensions: { type: "string" },
        components: { type: "string" },
        channel: { type: "string" },
        restart: { type: "boolean", default: false },
        "no-restart": { type: "boolean", default: false },
        "enable-glass": { type: "boolean", default: false },
        "dry-run": { type: "boolean", default: false },
        yes: { type: "boolean", default: false },
        json: { type: "boolean", default: false },
        static: { type: "boolean", default: false },
        plain: { type: "boolean", default: false },
        boring: { type: "boolean", default: false },
      },
      strict: true,
    });
    values = parsedArgs.values;
  } catch (err) {
    const message = err instanceof Error ? err.message : String(err);
    if (rawArgs.includes("--json")) writeJson({ error: message });
    else process.stderr.write(`error: ${message}\n`);
    return 2;
  }

  if (values.help) await usage(import.meta.path, 0);
  linuxOnly("Fluctus wizard");

  if (values.restart && values["no-restart"]) {
    const err = "cannot pass both --restart and --no-restart";
    if (values.json) writeJson({ error: err });
    else process.stderr.write(`error: ${err}\n`);
    return 2;
  }

  const restartFlag = values.restart
    ? true
    : values["no-restart"]
      ? false
      : undefined;

  const parsed = resolveWizardArgs({
    action: values.action,
    extensions: values.extensions ?? values.components,
    channel: values.channel,
    yes: values.yes,
    json: values.json,
    dryRun: values["dry-run"],
    restart: restartFlag,
    enableGlass: values["enable-glass"],
  });

  if (!parsed.ok) {
    if (values.json) writeJson({ error: parsed.error });
    else process.stderr.write(`error: ${parsed.error}\n`);
    return 2;
  }

  const paths = resolveWizardPaths();
  const statuses = detectExtensionStatus(paths);
  const versionInfo = await detectVersionInfo();
  const statusById = new Map(statuses.map((s) => [s.id, s]));
  const installedStatuses = statuses.filter((s) => s.installed);
  const installedCount = installedStatuses.length;
  const isFirstTime = installedCount === 0;
  const outdated = outdatedExtensions(statuses, versionInfo.checkoutVersion);

  const flags = parsed.value;
  const color: ColorMode | "auto" = values.plain ? "none" : "auto";
  const resolvedColor = resolveColorMode({
    color,
    isTTY: process.stdout.isTTY,
  });
  const hero = createHero({
    subtitle: "fluctus wizard",
    indent: "  ",
    durationMs: 1500,
    shimmerFadeMs: 450,
    reducedMotion: values.static,
    color,
    breathe: {
      mode: "wave",
      direction: "ltr",
      periodMs: 3600,
      minOpacity: 0.62,
    },
  });

  const interactive =
    !flags.json &&
    (flags.action === undefined ||
      ((flags.action === "manage" ||
        flags.action === "install" ||
        flags.action === "update" ||
        flags.action === "uninstall") &&
        (flags.extensions === undefined || flags.confirmed === undefined)));

  let breath: HeroBreathHandle | undefined;
  if (!flags.json && !values.boring) {
    process.stdout.write("\n");
    if (interactive && !values.static && !values.plain) {
      breath = await hero.mount({ reserveBelow: 15 });
      if (!breath.active) process.stdout.write("\n");
    } else {
      await hero.play({ breathe: false });
      process.stdout.write("\n");
    }
  }

  let action: WizardAction;
  let extensions: ComponentName[] = flags.extensions ?? [];
  let restartPlasmashell = flags.restartPlasmashell;
  let enableGlass = flags.enableGlass;
  let selectedChannel: Channel | undefined = flags.channel;
  let followChannel = flags.channel !== undefined;
  let depsChecked = false;

  const ensureDepsOnce = async (): Promise<
    { ok: true } | { ok: false; exitCode: number }
  > => {
    if (depsChecked) return { ok: true };
    const result = await ensureBuildDepsInteractive(
      color,
      resolvedColor,
      flags.dryRun,
      () => breath?.stop(),
    );
    if (result.ok) depsChecked = true;
    return result;
  };

  try {
    if (interactive && breath !== undefined && breath.active) {
      await breath.ready;
    }

    if (flags.action !== undefined) {
      action = flags.action;
    } else if (isFirstTime) {
      // First-time experience: verify build dependencies, pick release channel
      // when on a clean movable checkout, then choose extensions to install.
      const depsResult = await ensureDepsOnce();
      if (!depsResult.ok) return depsResult.exitCode;

      process.stdout.write(
        `  ${paint(formatVersionHeader(versionInfo, statuses), BRAND_RGB.inkMuted, resolvedColor)}\n\n`,
      );

      if (selectedChannel === undefined && versionInfo.movable) {
        const stableLabel = versionInfo.latestRelease
          ? `Stable release (${versionInfo.latestRelease})`
          : "Stable release";
        const pickedChannel = await select<Channel>({
          message: "Which Fluctus version do you want?",
          indent: "  ",
          color,
          initialValue: versionInfo.channel,
          options: [
            {
              value: "stable",
              label: stableLabel,
              hint: "recommended · tested releases",
            },
            {
              value: "main",
              label: "Latest main",
              hint: "newest changes · less tested",
            },
          ],
        });
        if (isCancel(pickedChannel)) return 130;
        selectedChannel = pickedChannel;
        followChannel = true;
      }

      action = "manage";
    } else {
      process.stdout.write(
        `  ${paint(formatVersionHeader(versionInfo, statuses), BRAND_RGB.inkMuted, resolvedColor)}\n\n`,
      );

      const manageHint =
        installedCount === statuses.length
          ? `${installedCount}/${statuses.length} installed · uncheck any to remove`
          : `${installedCount}/${statuses.length} installed · check to install, uncheck to remove`;
      const updateHint =
        outdated.length > 0
          ? `update available -> ${versionInfo.checkoutVersion}`
          : versionInfo.movable
            ? `fetch ${versionInfo.channel} & rebuild (${installedCount})`
            : `rebuild from local checkout (${installedCount})`;

      const currentChannelLabel =
        versionInfo.channel === "stable" && versionInfo.latestRelease
          ? `stable (${versionInfo.latestRelease})`
          : versionInfo.channel;

      const menuOptions: PromptOption<MenuAction>[] = [
        {
          value: "manage",
          label: "Manage extensions",
          hint: manageHint,
        },
        {
          value: "update",
          label: "Update installed",
          hint: updateHint,
        },
        {
          value: "channel",
          label: "Switch version channel",
          hint: `currently: ${currentChannelLabel}`,
        },
        {
          value: "doctor",
          label: "Check system health",
          hint: "build tools, libraries & KWin",
        },
      ];

      const picked = await select<MenuAction>({
        message: "What would you like to do?",
        indent: "  ",
        color,
        options: menuOptions,
      });
      if (isCancel(picked)) return 130;

      if (picked === "channel") {
        const stableLabel = versionInfo.latestRelease
          ? `Stable releases (${versionInfo.latestRelease})`
          : "Stable releases";
        const pickedChannel = await select<Channel>({
          message: "Choose Fluctus update channel",
          indent: "  ",
          color,
          initialValue: versionInfo.channel === "stable" ? "main" : "stable",
          options: [
            {
              value: "stable",
              label: stableLabel,
              hint:
                versionInfo.channel === "stable"
                  ? "tested releases · current"
                  : "recommended · tested releases",
            },
            {
              value: "main",
              label: "Latest main",
              hint:
                versionInfo.channel === "main"
                  ? "newest changes · current"
                  : "newest changes · less tested",
            },
          ],
        });
        if (isCancel(pickedChannel)) return 130;

        if (pickedChannel === versionInfo.channel) {
          breath?.stop();
          process.stdout.write(
            `\n  Already following the ${pickedChannel} channel.\n\n`,
          );
          return 0;
        }

        if (!versionInfo.movable) {
          breath?.stop();
          if (!flags.dryRun) await saveChannel(pickedChannel);
          const where = versionInfo.branch
            ? `branch ${versionInfo.branch}`
            : versionInfo.tag
              ? `tag ${versionInfo.tag}`
              : "a detached HEAD";
          const dirtyNote = versionInfo.dirty ? " with local changes" : "";
          process.stdout.write(
            `\n  ${flags.dryRun ? "Dry run: would save" : "Saved"} update channel: ${pickedChannel}.\n` +
              `  This checkout is on ${where}${dirtyNote}, so git was not moved — it will apply once you're on a clean main or release tag.\n\n`,
          );
          return 0;
        }

        const updateNow = await confirm({
          message: `Update installed extensions to the ${pickedChannel} channel now?`,
          indent: "  ",
          color,
          initialValue: true,
          active: "Update now",
          inactive: "Save only",
        });
        if (isCancel(updateNow)) return 130;

        if (!updateNow) {
          breath?.stop();
          if (!flags.dryRun) await saveChannel(pickedChannel);
          process.stdout.write(
            `\n  ${flags.dryRun ? "Dry run: would switch" : "Switched"} update channel to ${pickedChannel}.\n  Run \`just wizard\` -> Update installed when ready.\n\n`,
          );
          return 0;
        }

        selectedChannel = pickedChannel;
        followChannel = true;
        action = "update";
      } else {
        action = picked;
      }
    }

    if (action === "manage" && flags.extensions === undefined) {
      const initialValues = NAMES.filter((id) => {
        const st = statusById.get(id);
        if (!st) return false;
        return isFirstTime ? st.buildable : st.installed;
      });

      const picked = await multiselect<ComponentName>({
        message: isFirstTime
          ? "Choose Fluctus extensions to install"
          : "Manage Fluctus extensions (checked = installed, unchecked = removed)",
        indent: "  ",
        color,
        required: false,
        initialValues,
        options: NAMES.map((id) => {
          const st = statusById.get(id);
          if (!st) {
            return { value: id, label: EXTENSION_SHORT_NAMES[id] };
          }
          return {
            value: id,
            label: EXTENSION_SHORT_NAMES[id],
            hint: formatManageOptionHint(
              st,
              isFirstTime,
              versionInfo.checkoutVersion,
            ),
            // Allow unchecking an already-installed extension even if buildable is false.
            disabled: !st.installed && !st.buildable,
          };
        }),
      });
      if (isCancel(picked)) return 130;
      extensions = picked;
    } else if (action === "update" && flags.extensions === undefined) {
      if (installedCount === 0) {
        breath?.stop();
        process.stdout.write(
          "\n  No Fluctus extensions are installed yet. Run `just wizard` to install them.\n\n",
        );
        return 0;
      }

      const buildableInstalled = installedStatuses.filter((s) => s.buildable);
      if (buildableInstalled.length === 0) {
        breath?.stop();
        process.stderr.write(
          "\n  Installed extensions cannot be rebuilt right now (run `just doctor` for details).\n\n",
        );
        return 1;
      }

      if (versionInfo.movable) {
        // Following a release channel moves the whole checkout, so update all
        // installed extensions together to keep every extension on one version.
        selectedChannel ??= versionInfo.channel;
        followChannel = true;
        extensions = buildableInstalled.map((s) => s.id);
      } else if (installedStatuses.length === 1 && buildableInstalled[0]) {
        extensions = [buildableInstalled[0].id];
      } else {
        const picked = await multiselect<ComponentName>({
          message: "Select installed extensions to update",
          indent: "  ",
          color,
          required: true,
          initialValues: buildableInstalled.map((s) => s.id),
          options: installedStatuses.map((st) => ({
            value: st.id,
            label: EXTENSION_SHORT_NAMES[st.id],
            hint: st.buildable
              ? st.installedVersion &&
                st.installedVersion !== versionInfo.checkoutVersion
                ? `${EXTENSION_DESCRIPTIONS[st.id]} · ${st.installedVersion} -> ${versionInfo.checkoutVersion}`
                : EXTENSION_DESCRIPTIONS[st.id]
              : `${EXTENSION_DESCRIPTIONS[st.id]} · missing KWin dev files`,
            disabled: !st.buildable,
          })),
        });
        if (isCancel(picked)) return 130;
        extensions = picked;
      }
    } else if (
      (action === "install" || action === "uninstall") &&
      flags.extensions === undefined
    ) {
      if (action === "uninstall" && installedCount === 0) {
        breath?.stop();
        process.stdout.write("\n  No Fluctus extensions are installed.\n\n");
        return 0;
      }

      const candidateIds =
        action === "uninstall"
          ? installedStatuses.map((s) => s.id)
          : [...NAMES];
      const initialValues = candidateIds.filter((id) => {
        const st = statusById.get(id);
        if (!st) return false;
        return action === "install" ? !st.installed && st.buildable : true;
      });

      const picked = await multiselect<ComponentName>({
        message:
          action === "install"
            ? "Select extensions to install"
            : "Select extensions to remove",
        indent: "  ",
        color,
        required: true,
        initialValues,
        options: candidateIds.map((id) => {
          const st = statusById.get(id);
          const hintParts = [EXTENSION_DESCRIPTIONS[id]];
          if (action === "install" && st?.installed)
            hintParts.push("installed");
          if (action === "install" && st?.buildable === false) {
            hintParts.push("missing KWin dev files");
          }
          return {
            value: id,
            label: EXTENSION_SHORT_NAMES[id],
            hint: hintParts.join(" · "),
            disabled: action === "install" && st?.buildable === false,
          };
        }),
      });
      if (isCancel(picked)) return 130;
      extensions = picked;
    }

    let managePlan: ManagePlan | undefined =
      action === "manage" ? planManageChanges(statuses, extensions) : undefined;

    if (
      action === "manage" &&
      managePlan !== undefined &&
      managePlan.toInstall.length > 0 &&
      !flags.json &&
      !flags.confirmed
    ) {
      const keptOutdatedBuildable = managePlan.kept.filter((id) => {
        const st = statusById.get(id);
        return (
          st?.buildable &&
          st.installedVersion !== undefined &&
          st.installedVersion !== versionInfo.checkoutVersion
        );
      });
      if (keptOutdatedBuildable.length > 0) {
        const names = keptOutdatedBuildable
          .map((id) => EXTENSION_SHORT_NAMES[id])
          .join(", ");
        const align = await confirm({
          message: `Also update ${names} so every extension is on ${versionInfo.checkoutVersion}?`,
          indent: "  ",
          color,
          initialValue: true,
          active: "Update all",
          inactive: "Keep as-is",
        });
        if (isCancel(align)) return 130;
        if (align) {
          managePlan = planManageChanges(
            statuses,
            extensions,
            keptOutdatedBuildable,
          );
        }
      }
    }

    if (
      action === "manage" &&
      managePlan !== undefined &&
      managePlan.toInstall.length === 0 &&
      managePlan.toUninstall.length === 0 &&
      managePlan.toUpdate.length === 0
    ) {
      breath?.stop();
      if (flags.json) {
        writeJson({
          action,
          version: versionInfo.checkoutVersion,
          channel: selectedChannel ?? versionInfo.channel,
          desired: managePlan.desired,
          toInstall: [],
          toUninstall: [],
          toUpdate: [],
          kept: managePlan.kept,
          dryRun: flags.dryRun,
          commands: [],
          exitCode: 0,
          results: [],
        });
      } else if (isFirstTime) {
        process.stdout.write(
          "\n  No extensions selected — nothing to install.\n\n",
        );
      } else {
        const countWord =
          managePlan.kept.length === statuses.length
            ? `all ${managePlan.kept.length}`
            : String(managePlan.kept.length);
        const noun = managePlan.kept.length === 1 ? "extension" : "extensions";
        process.stdout.write(
          `\n  No changes — keeping ${countWord} installed ${noun}.\n  Tip: choose "Update installed" to check for updates and rebuild.\n\n`,
        );
      }
      return 0;
    }

    const willBuild =
      action === "install" ||
      action === "update" ||
      (action === "manage" &&
        managePlan !== undefined &&
        (managePlan.toInstall.length > 0 || managePlan.toUpdate.length > 0));
    if (willBuild && !flags.json && flags.action === undefined) {
      const depsResult = await ensureDepsOnce();
      if (!depsResult.ok) return depsResult.exitCode;
    }

    const updatingList =
      action === "update"
        ? extensions
        : action === "manage" && managePlan
          ? managePlan.toUpdate
          : [];
    if (
      updatingList.length > 0 &&
      updatingList.some(isApplet) &&
      restartPlasmashell === undefined &&
      !flags.json &&
      !flags.confirmed
    ) {
      const picked = await confirm({
        message: "Restart plasmashell once after updating?",
        indent: "  ",
        color,
        initialValue: true,
        active: "Yes",
        inactive: "No",
      });
      if (isCancel(picked)) return 130;
      restartPlasmashell = picked;
    }

    const newlyInstalling =
      action === "manage" && managePlan
        ? managePlan.toInstall
        : action === "install"
          ? extensions
          : [];

    if (
      newlyInstalling.includes("glass") &&
      !enableGlass &&
      !flags.json &&
      !flags.confirmed
    ) {
      const picked = await confirm({
        message: "Enable Fluctus Glass in KWin after installing?",
        indent: "  ",
        color,
        initialValue: true,
        active: "Enable",
        inactive: "Skip",
      });
      if (isCancel(picked)) return 130;
      enableGlass = picked;
    }

    const planOptions: PlanOptions = {
      restartPlasmashell,
      enableGlass,
      channel: selectedChannel,
      followChannel,
      latestRelease: versionInfo.latestRelease,
    };

    const commands = buildWizardCommands(
      action,
      extensions,
      planOptions,
      statuses,
      managePlan,
    );

    if (action === "status") {
      breath?.stop();
      if (flags.json) {
        writeJson({
          action,
          version: versionInfo.checkoutVersion,
          channel: versionInfo.channel,
          latestRelease: versionInfo.latestRelease,
          movable: versionInfo.movable,
          stateDir: paths.stateDir,
          extensions: statuses.map((s) => ({
            ...s,
            outdated:
              s.installed &&
              s.installedVersion !== undefined &&
              s.installedVersion !== versionInfo.checkoutVersion,
          })),
        });
      } else {
        const releaseNote = versionInfo.latestRelease
          ? `, latest release: ${versionInfo.latestRelease}`
          : "";
        process.stdout.write(
          `\n  Fluctus: ${versionInfo.checkoutVersion} (channel: ${versionInfo.channel}${releaseNote})\n` +
            `  State:   ${paths.stateDir}\n` +
            `${formatStatusLines(statuses, versionInfo.checkoutVersion).join("\n")}\n\n`,
        );
      }
      return 0;
    }

    if (
      commands.length > 0 &&
      action !== "doctor" &&
      !flags.confirmed &&
      !flags.json &&
      !flags.dryRun
    ) {
      const planLines = formatActionPlanLines(
        action,
        extensions,
        planOptions,
        managePlan,
      );
      printPlanPreview(planLines, resolvedColor);

      const copy = confirmPromptCopy(action, managePlan);
      const picked = await confirm({
        message: copy.message,
        indent: "  ",
        color,
        initialValue: true,
        active: copy.active,
        inactive: "Cancel",
      });
      if (isCancel(picked) || !picked) return 130;
    }

    if (flags.dryRun) {
      breath?.stop();
      if (flags.json) {
        writeJson({
          action,
          version: versionInfo.checkoutVersion,
          channel: selectedChannel ?? versionInfo.channel,
          extensions,
          ...(managePlan
            ? {
                desired: managePlan.desired,
                toInstall: managePlan.toInstall,
                toUninstall: managePlan.toUninstall,
                kept: managePlan.kept,
              }
            : {}),
          dryRun: true,
          commands: commands.map((c) => c.label),
        });
      } else {
        process.stdout.write("\n  Dry run (not executed):\n");
        for (const cmd of commands) {
          process.stdout.write(`    ${cmd.label}\n`);
        }
        process.stdout.write("\n");
      }
      return 0;
    }

    const needsJust = commands.some((c) => c.args[0] === "just");

    // Following a channel can land on a release that predates some extensions, so what runs
    // after it is planned only once the checkout has moved.
    const requested = [...newlyInstalling, ...updatingList];
    const followEnd = commands.findIndex((c) => c.args.includes("follow")) + 1;
    const firstCommands =
      followEnd > 0 ? commands.slice(0, followEnd) : commands;
    let skipped: ComponentName[] = [];
    const commandsAfterFollow = (): PlannedCommand[] => {
      if (followEnd === 0) return [];
      skipped = missingExtensions(ROOT, requested);
      return planAfterFollow(
        action,
        extensions,
        planOptions,
        skipped,
        managePlan,
      );
    };
    const wasShipped = (id: ComponentName): boolean => !skipped.includes(id);
    const nothingShipped = (): boolean =>
      requested.length > 0 && skipped.length === requested.length;

    if (flags.json) {
      breath?.stop();
      if (needsJust && !have("just")) {
        writeJson({ error: "just not found on PATH" });
        return 1;
      }
      const results: {
        command: string;
        exitCode: number;
        stdout: string;
        stderr: string;
      }[] = [];
      const runAll = (batch: readonly PlannedCommand[]): number => {
        for (const cmd of batch) {
          const res = Bun.spawnSync([...cmd.args], {
            cwd: ROOT,
            stdin: "ignore",
            stdout: "pipe",
            stderr: "pipe",
          });
          const exitCode = res.exitCode ?? 1;
          results.push({
            command: cmd.label,
            exitCode,
            stdout: new TextDecoder().decode(res.stdout),
            stderr: new TextDecoder().decode(res.stderr),
          });
          if (exitCode !== 0) return exitCode;
        }
        return 0;
      };
      let finalCode = runAll(firstCommands);
      if (finalCode === 0) finalCode = runAll(commandsAfterFollow());
      if (finalCode === 0 && nothingShipped()) finalCode = 1;
      const installedVersion =
        finalCode === 0
          ? await recordInstalledVersions(
              paths.stateDir,
              requested.filter(wasShipped),
            )
          : undefined;
      writeJson({
        action,
        version: installedVersion ?? versionInfo.checkoutVersion,
        channel: selectedChannel ?? versionInfo.channel,
        extensions,
        ...(managePlan
          ? {
              desired: managePlan.desired,
              toInstall: managePlan.toInstall,
              toUninstall: managePlan.toUninstall,
              kept: managePlan.kept,
            }
          : {}),
        skipped,
        dryRun: false,
        exitCode: finalCode,
        results,
      });
      return finalCode;
    }

    if (needsJust) need(["just"]);
    const mutatesPrefix =
      action === "manage" ||
      action === "install" ||
      action === "update" ||
      action === "uninstall";
    // Stop the breathing overlay before streaming output so scrolled logs
    // or expanded doctor output can never be overwritten at the old topRow.
    breath?.stop();
    if (mutatesPrefix && !ensureSudoCached(() => breath?.stop())) {
      process.stderr.write("error: sudo authentication failed\n");
      return 1;
    }
    const collapse = action !== "doctor";
    let code = await runCommands(firstCommands, color, collapse);
    if (code === 0) {
      const rest = commandsAfterFollow();
      if (skipped.length > 0) {
        const names = skipped.map((id) => EXTENSION_SHORT_NAMES[id]).join(", ");
        process.stdout.write(
          `  Skipping ${names}: not in ${await checkoutVersion()}. Use the main channel to get unreleased extensions.\n`,
        );
      }
      code = nothingShipped() ? 1 : await runCommands(rest, color, collapse);
    }

    if (code === 0) {
      const finalVersion =
        (await recordInstalledVersions(
          paths.stateDir,
          requested.filter(wasShipped),
        )) ?? versionInfo.checkoutVersion;

      const updatedSet = new Set(updatingList);
      const keptOutdated =
        action === "manage" && managePlan
          ? managePlan.kept.filter((id) => {
              if (updatedSet.has(id)) return false;
              const st = statusById.get(id);
              return (
                st?.installedVersion !== undefined &&
                st.installedVersion !== finalVersion
              );
            })
          : [];

      const nextSteps = formatNextSteps(
        newlyInstalling.filter(wasShipped),
        updatingList.filter(wasShipped),
        enableGlass,
        keptOutdated,
        finalVersion,
      );
      if (nextSteps.length > 0) {
        process.stdout.write("\n");
        for (const note of nextSteps) {
          process.stdout.write(`  ${note}\n`);
        }
        process.stdout.write("\n");
      }
    }
    return code;
  } finally {
    breath?.stop();
  }
}

if (import.meta.main) {
  process.exitCode = await runWizard();
}
