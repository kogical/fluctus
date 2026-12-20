#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Interactive install, update, uninstall, status, and doctor wizard for Fluctus.
//
//   cli.ts [--action install|update|uninstall|status|doctor]
//          [--extensions dock,battery,updater,media,glass] [--restart|--no-restart]
//          [--enable-glass] [--dry-run] [--yes] [--json] [--static] [--plain] [--boring] [--help]
import { parseArgs } from "node:util";

import {
  type ColorMode,
  confirm,
  createHero,
  type HeroBreathHandle,
  isCancel,
  multiselect,
  runWithLogViewport,
  select,
} from "@kogical/kit";

import { writable } from "../install/manifest.ts";
import { have, linuxOnly, need, ROOT, usage } from "../lib/cli.ts";
import { type ComponentName, isApplet, NAMES } from "../lib/components.ts";
import { prefix } from "../lib/paths.ts";
import { buildInstallDepsCommand, checkWizardDependencies } from "./deps.ts";
import {
  buildWizardCommands,
  detectExtensionStatus,
  EXTENSION_DESCRIPTIONS,
  formatStatusLines,
  type PlannedCommand,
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
      errorTailLines: 25,
      collapseOnSuccess,
      indent: "  ",
      color,
    });
    if (result.exitCode !== 0) {
      return result.exitCode;
    }
  }
  return 0;
}

async function runWizard(): Promise<number> {
  const rawArgs = Bun.argv.slice(2);
  let values: {
    help: boolean;
    action?: string | undefined;
    extensions?: string | undefined;
    components?: string | undefined;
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
  const statusById = new Map(statuses.map((s) => [s.id, s]));
  const installedCount = statuses.filter((s) => s.installed).length;

  const flags = parsed.value;
  const color: ColorMode | "auto" = values.plain ? "none" : "auto";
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
      ((flags.action === "install" ||
        flags.action === "update" ||
        flags.action === "uninstall") &&
        (flags.extensions === undefined || flags.confirmed === undefined)));

  let breath: HeroBreathHandle | undefined;
  if (!flags.json && !values.boring) {
    process.stdout.write("\n");
    if (interactive && !values.static && !values.plain) {
      breath = await hero.mount({ reserveBelow: 12 });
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

  try {
    if (interactive && breath !== undefined && breath.active) {
      await breath.ready;
    }

    if (flags.action !== undefined) {
      action = flags.action;
    } else {
      let deps = checkWizardDependencies();
      if (!deps.ok) {
        if (!deps.hasPacman) {
          breath?.stop();
          const hintBlock = deps.manualInstallHint
            ? `\n  Suggested command:\n    ${deps.manualInstallHint}\n`
            : "";
          process.stderr.write(
            `\n  Missing required build dependencies:\n${deps.missingLabels.map((label) => `    - ${label}`).join("\n")}\n${hintBlock}\n  Automatic installation only supports pacman (Arch-based distros). Install them manually and re-run \`just wizard\`.\n\n`,
          );
          return 1;
        }

        const installCmd = buildInstallDepsCommand(deps.missingPacmanPackages);
        const installLabel = installCmd.join(" ");
        const choice = await select<"install-deps">({
          message: "Missing required build dependencies",
          indent: "  ",
          color,
          options: [
            {
              value: "install-deps",
              label: "Install build dependencies",
              hint: installLabel,
            },
          ],
        });
        if (isCancel(choice)) return 130;

        if (flags.dryRun) {
          breath?.stop();
          process.stdout.write(
            `\n  Dry run (not executed):\n    ${installLabel}\n\n`,
          );
          return 0;
        }

        // Stop the breathing overlay and run pacman with inherited stdio so
        // sudo and pacman provider/conflict prompts stay interactive.
        breath?.stop();
        const pacmanRes = Bun.spawnSync(installCmd, {
          cwd: ROOT,
          stdin: "inherit",
          stdout: "inherit",
          stderr: "inherit",
        });
        if (pacmanRes.exitCode !== 0) return pacmanRes.exitCode ?? 1;

        deps = checkWizardDependencies();
        if (!deps.ok) {
          process.stderr.write(
            `\n  Still missing required build dependencies: ${deps.missingLabels.join(", ")}\n\n`,
          );
          return 1;
        }
      }

      const picked = await select<WizardAction>({
        message: "What do you want to do?",
        indent: "  ",
        color,
        options: [
          {
            value: "install",
            label: "Install extensions",
            hint: `${installedCount}/${statuses.length} installed`,
          },
          {
            value: "update",
            label: "Update installed extensions",
            disabled: installedCount === 0,
            hint:
              installedCount === 0
                ? "none installed"
                : "safe unlink + reinstall",
          },
          {
            value: "uninstall",
            label: "Uninstall extensions",
            disabled: installedCount === 0,
            hint:
              installedCount === 0
                ? "none installed"
                : "remove manifests & files",
          },
          {
            value: "status",
            label: "Show install status",
            hint: "check installed manifests",
          },
          {
            value: "doctor",
            label: "Run doctor checks",
            hint: "build tools & libraries",
          },
        ],
      });
      if (isCancel(picked)) return 130;
      action = picked;
    }

    if (
      (action === "install" || action === "update" || action === "uninstall") &&
      flags.extensions === undefined
    ) {
      const initialValues = NAMES.filter((id) => {
        const st = statusById.get(id);
        if (!st) return false;
        if (action === "install") return !st.installed && st.buildable;
        return st.installed;
      });

      const picked = await multiselect<ComponentName>({
        message:
          action === "install"
            ? "Select extensions to install"
            : action === "update"
              ? "Select extensions to update"
              : "Select extensions to uninstall",
        indent: "  ",
        color,
        required: true,
        initialValues,
        options: NAMES.map((id) => {
          const st = statusById.get(id);
          const disabled =
            action === "uninstall" ? !st?.installed : st?.buildable === false;
          const hintParts = [EXTENSION_DESCRIPTIONS[id]];
          if (st?.installed) hintParts.push("installed");
          if (st?.buildable === false) hintParts.push("missing KWin");
          return {
            value: id,
            label: id,
            hint: hintParts.join(" / "),
            disabled,
          };
        }),
      });
      if (isCancel(picked)) return 130;
      extensions = picked;
    }

    const hasApplet = extensions.some(isApplet);
    if (
      action === "update" &&
      hasApplet &&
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

    if (
      action === "install" &&
      extensions.includes("glass") &&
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

    const commands = buildWizardCommands(action, extensions, {
      restartPlasmashell,
      enableGlass,
    });

    if (action === "status") {
      breath?.stop();
      if (flags.json) {
        writeJson({
          action,
          stateDir: paths.stateDir,
          extensions: statuses,
        });
      } else {
        process.stdout.write(
          `\n  State: ${paths.stateDir}\n${formatStatusLines(statuses).join("\n")}\n\n`,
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
      const summary = commands.map((c) => c.label).join("  &&  ");
      const picked = await confirm({
        message: `Run: ${summary}?`,
        indent: "  ",
        color,
        initialValue: true,
        active: "Run",
        inactive: "Cancel",
      });
      if (isCancel(picked) || !picked) return 130;
    }

    if (flags.dryRun) {
      breath?.stop();
      if (flags.json) {
        writeJson({
          action,
          extensions,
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
      let finalCode = 0;
      for (const cmd of commands) {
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
        if (exitCode !== 0) {
          finalCode = exitCode;
          break;
        }
      }
      writeJson({
        action,
        extensions,
        dryRun: false,
        exitCode: finalCode,
        results,
      });
      return finalCode;
    }

    if (needsJust) need(["just"]);
    const mutatesPrefix =
      action === "install" || action === "update" || action === "uninstall";
    // Stop the breathing overlay before streaming output so scrolled logs
    // or expanded doctor output can never be overwritten at the old topRow.
    breath?.stop();
    if (mutatesPrefix && !ensureSudoCached(() => breath?.stop())) {
      process.stderr.write("error: sudo authentication failed\n");
      return 1;
    }
    const code = await runCommands(commands, color, action !== "doctor");

    if (
      code === 0 &&
      (action === "install" || action === "update") &&
      extensions.includes("glass")
    ) {
      process.stdout.write(
        "\n  Reminder: log out and back in to run new Fluctus Glass code (KWin keeps the plugin loaded at login), or test with `just glass nested`.\n\n",
      );
    }
    return code;
  } finally {
    breath?.stop();
  }
}

if (import.meta.main) {
  process.exitCode = await runWizard();
}
