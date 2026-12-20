// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Thin wrapper around `checkRequiredBuildDeps` so `just wizard` and `just doctor`
// share one dependency list with zero duplication.
import {
  checkRequiredBuildDeps,
  type RequiredDepProbe,
} from "../doctor/cli.ts";
import {
  INSTALL,
  type PackageManager,
  packagesFor,
} from "../doctor/packages.ts";
import { have } from "../lib/cli.ts";

export interface DepCheckResult {
  ok: boolean;
  pm: PackageManager | undefined;
  missingLabels: readonly string[];
  missingPacmanPackages: readonly string[];
  hasPacman: boolean;
  manualInstallHint?: string | undefined;
}

export function buildInstallDepsCommand(packages: readonly string[]): string[] {
  return ["sudo", "pacman", "-S", "--needed", ...packages];
}

function packagesWithJust(
  pm: PackageManager,
  keys: readonly string[],
): string[] {
  const out: string[] = [];
  if (keys.includes("just")) out.push("just");
  for (const pkg of packagesFor(pm, keys)) {
    if (!out.includes(pkg)) out.push(pkg);
  }
  return out;
}

export function checkWizardDependencies(
  probe: RequiredDepProbe = {},
): DepCheckResult {
  const hasBin = probe.hasBin ?? have;
  const hasPacman = hasBin("pacman");
  const doctorResult = checkRequiredBuildDeps(probe);

  const missingKeys: string[] = [];
  const missingLabels: string[] = [];

  if (!hasBin("just")) {
    missingKeys.push("just");
    missingLabels.push("just");
  }
  for (const dep of doctorResult.missing) {
    missingKeys.push(dep.key);
    missingLabels.push(dep.label);
  }

  const missingPacmanPackages = packagesWithJust("pacman", missingKeys);

  let manualInstallHint: string | undefined;
  if (
    missingKeys.length > 0 &&
    doctorResult.pm !== undefined &&
    doctorResult.pm !== "pacman"
  ) {
    const pkgs = packagesWithJust(doctorResult.pm, missingKeys);
    if (pkgs.length > 0) {
      manualInstallHint = `${INSTALL[doctorResult.pm]} ${pkgs.join(" ")}`;
    }
  }

  return {
    ok: missingKeys.length === 0,
    pm: doctorResult.pm,
    missingLabels,
    missingPacmanPackages,
    hasPacman,
    manualInstallHint,
  };
}
