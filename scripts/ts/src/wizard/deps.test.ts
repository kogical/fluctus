// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { describe, expect, test } from "bun:test";

import { REQUIRED_CMAKE_CONFIGS } from "../doctor/cli.ts";
import { buildInstallDepsCommand, checkWizardDependencies } from "./deps.ts";

describe("fluctus wizard dependency checks", () => {
  test("reports missing required tools and dedupes pacman packages", () => {
    const presentConfigs = new Map(
      REQUIRED_CMAKE_CONFIGS.filter(
        ([key]) => key !== "Qt6Core" && key !== "Qt6Gui",
      ).map(([key]) => [key, `/usr/lib/cmake/${key}/${key}Config.cmake`]),
    );

    const result = checkWizardDependencies({
      hasBin: (bin) => bin === "cmake" || bin === "ninja" || bin === "pacman",
      cmakeConfigs: presentConfigs,
    });

    expect(result.ok).toBe(false);
    expect(result.hasPacman).toBe(true);
    expect(result.missingPacmanPackages).toEqual([
      "just",
      "gcc",
      "rust",
      "qt6-base",
    ]);
    expect(buildInstallDepsCommand(result.missingPacmanPackages)).toEqual([
      "sudo",
      "pacman",
      "-S",
      "--needed",
      "just",
      "gcc",
      "rust",
      "qt6-base",
    ]);
  });

  test("formats a copy-pasteable manual hint on apt distros", () => {
    const presentConfigs = new Map(
      REQUIRED_CMAKE_CONFIGS.map(([key]) => [
        key,
        `/usr/lib/cmake/${key}/${key}Config.cmake`,
      ]),
    );

    const result = checkWizardDependencies({
      hasBin: (bin) => bin === "just" || bin === "cmake" || bin === "apt-get",
      cmakeConfigs: presentConfigs,
    });

    expect(result.ok).toBe(false);
    expect(result.hasPacman).toBe(false);
    expect(result.manualInstallHint).toBe(
      "sudo apt install ninja-build g++ cargo",
    );
  });
});
