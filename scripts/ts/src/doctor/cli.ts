#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// `just doctor`: check the build tools and libraries every component needs, name the packages to
// install (pacman, apt or dnf) and say what to run next. Also catches a build tree or an installed
// Fluctus Glass left stale by a system upgrade.
//
// Usage: bun src/doctor/cli.ts
import { existsSync, readdirSync } from "node:fs";
import path from "node:path";

import { $ } from "bun";

import { savedChannel } from "../install/channel.ts";
import { have, main, MIN_BUN, linuxOnly } from "../lib/cli.ts";
import { cacheValue } from "../lib/cmake.ts";
import { buildDir, preset, stateDir } from "../lib/paths.ts";
import { bold, green, red, yellow } from "../lib/term.ts";
import { checkoutVersion } from "../release/version.ts";
import {
  INSTALL,
  type PackageManager,
  PACKAGES,
  packagesFor,
} from "./packages.ts";

const packageManager = (): PackageManager | undefined =>
  have("pacman")
    ? "pacman"
    : have("apt-get")
      ? "apt"
      : have("dnf")
        ? "dnf"
        : undefined;

/** /usr, /usr/local and $CMAKE_PREFIX_PATH (Nix, custom prefixes). */
const searchRoots = (): string[] =>
  [
    "/usr",
    "/usr/local",
    ...(Bun.env.CMAKE_PREFIX_PATH ?? "").split(":"),
  ].filter(Boolean);

/** Directories matching `<root>/lib/*-linux-gnu*` style multiarch folders. */
function multiarch(root: string, sub = ""): string[] {
  const lib = path.join(root, "lib");
  if (!existsSync(lib)) return [];
  return readdirSync(lib)
    .filter((name) => name.includes("-linux-gnu"))
    .map((name) => path.join(lib, name, sub))
    .filter((dir) => existsSync(dir));
}

/** Every CMake package config under the search roots, keyed by package name. */
function cmakeConfigs(): Map<string, string> {
  const dirs = searchRoots().flatMap((root) =>
    ["lib/cmake", "lib64/cmake", "share/ECM/cmake"]
      .map((sub) => path.join(root, sub))
      .concat(multiarch(root, "cmake")),
  );
  const configs = new Map<string, string>();
  // Bun.Glob doesn't take a `/` inside braces, so each depth is its own pattern.
  const globs = [new Bun.Glob("*.cmake"), new Bun.Glob("*/*.cmake")];
  for (const dir of dirs.filter((d) => existsSync(d))) {
    for (const glob of globs) {
      for (const file of glob.scanSync({
        cwd: dir,
        absolute: true,
        onlyFiles: true,
      })) {
        const name = /^(.+?)(-config|Config)\.cmake$/.exec(
          path.basename(file),
        )?.[1];
        if (name && !configs.has(name)) configs.set(name, file);
      }
    }
  }
  return configs;
}

/** The compiler's own header search path, plus <root>/include. */
async function includeDirs(): Promise<string[]> {
  const dirs: string[] = [];
  if (have("c++")) {
    const out = await $`c++ -x c++ -E -v - < /dev/null`.nothrow().quiet();
    const text = out.stderr.toString();
    const start = text.indexOf("#include <...>");
    const end = text.indexOf("End of search");
    if (start >= 0 && end > start) {
      for (const line of text.slice(start, end).split("\n").slice(1))
        if (line.startsWith(" ")) dirs.push(line.trim());
    }
  }
  return [...dirs, ...searchRoots().map((root) => path.join(root, "include"))];
}

const libDirs = (): string[] =>
  searchRoots().flatMap((root) =>
    [path.join(root, "lib"), path.join(root, "lib64")].concat(multiarch(root)),
  );

const hasFile = (name: string, dirs: readonly string[]): boolean =>
  dirs.some((dir) => existsSync(path.join(dir, name)));

/** The KWin version a built effect targets: KWin loads an effect only if its plugin IID names its exact version. */
async function effectKwinVersion(so: string): Promise<string | undefined> {
  const bytes = await Bun.file(so).bytes();
  const match = /org\.kde\.kwin\.EffectPluginFactory([0-9.]*)/.exec(
    new TextDecoder("latin1").decode(bytes),
  );
  return match?.[1];
}

/** The version of Bun pinned in scripts/ts/package.json (`packageManager`). */
async function pinnedBun(): Promise<string | undefined> {
  const pkg: unknown = await Bun.file(
    path.join(import.meta.dir, "../../package.json"),
  ).json();
  if (typeof pkg !== "object" || pkg === null || !("packageManager" in pkg))
    return undefined;
  return String(pkg.packageManager).replace(/^bun@/, "");
}

class Report {
  readonly missingRequired: string[] = [];
  readonly missingGlass: string[] = [];
  constructor(readonly pm: PackageManager | undefined) {}

  ok(label: string): void {
    console.log(`  ${green("ok")}       ${label}`);
  }

  missing(
    label: string,
    key: string,
    group: "required" | "glass" = "required",
  ): void {
    const hint = this.pm ? ` (${PACKAGES[key]?.[this.pm] ?? key})` : "";
    console.log(`  ${red("missing")}  ${label}${hint}`);
    (group === "glass" ? this.missingGlass : this.missingRequired).push(key);
  }

  check(
    found: boolean,
    label: string,
    key: string,
    group: "required" | "glass" = "required",
  ): void {
    if (found) this.ok(label);
    else this.missing(label, key, group);
  }
}

async function doctor(): Promise<number> {
  const pm = packageManager();
  const report = new Report(pm);
  const configs = cmakeConfigs();
  const config = (
    name: string,
    label: string,
    group: "required" | "glass",
  ): void => report.check(configs.has(name), label, name, group);

  console.log(
    `Fluctus ${await checkoutVersion()}, following the ${await savedChannel()} channel (just update channel=stable|main)\n`,
  );
  console.log(bold("Build tools"));
  for (const tool of ["cmake", "ninja", "c++", "cargo"])
    report.check(have(tool), tool, tool);
  const pinned = await pinnedBun();
  const bunOk = Bun.semver.satisfies(Bun.version, `>=${MIN_BUN}`);
  console.log(
    `  ${bunOk ? green("ok") : yellow("old")}       bun ${Bun.version}${pinned && pinned !== Bun.version ? ` (scripts pin ${pinned})` : ""}`,
  );
  const optional = [
    "ccache",
    "sccache",
    "mold",
    "lld",
    "run-clang-tidy",
    "rsvg-convert",
  ].filter(have);
  if (optional.length > 0) console.log(`  optional: ${optional.join(" ")}`);

  console.log(
    `\n${bold("Libraries for Fluctus Dock, Battery, Updater and Media")}`,
  );
  config("ECM", "extra-cmake-modules", "required");
  for (const module of [
    "Core",
    "Gui",
    "DBus",
    "Network",
    "Qml",
    "Quick",
    "ShaderTools",
    "Test",
  ]) {
    config(`Qt6${module}`, `Qt 6 ${module}`, "required");
  }
  for (const fw of [
    "WindowSystem",
    "CoreAddons",
    "Config",
    "GuiAddons",
    "I18n",
    "ItemModels",
    "GlobalAccel",
    "Service",
    "KIO",
  ]) {
    config(`KF6${fw}`, `KF6 ${fw}`, "required");
  }
  config("Plasma", "libplasma", "required");
  config(
    "KF6PulseAudioQt",
    "PulseAudioQt (per-app volume in Fluctus Media)",
    "required",
  );
  config("PlasmaActivitiesStats", "Plasma Activities Stats", "required");
  config("LibTaskManager", "Plasma task manager library", "required");

  console.log(
    `\n${bold("Libraries for Fluctus Glass (optional; the rest builds without them)")}`,
  );
  config("KWin", "KWin development files", "glass");
  config("KDecoration3", "KDecoration3", "glass");
  config("Qt6Widgets", "Qt 6 Widgets", "glass");
  for (const fw of ["ConfigWidgets", "KCMUtils", "WidgetsAddons"])
    config(`KF6${fw}`, `KF6 ${fw}`, "glass");
  // KWin 6.8.4 and later include <vulkan/vulkan_core.h> in their headers.
  report.check(
    hasFile("vulkan/vulkan_core.h", await includeDirs()),
    "Vulkan headers",
    "vulkan_core.h",
    "glass",
  );
  report.check(
    hasFile("libvulkan.so", libDirs()),
    "Vulkan library",
    "libvulkan.so",
    "glass",
  );

  // --- Stale state left behind by upgrades ---
  const stale: string[] = [];
  let needsReconfigure = false;
  const cargoCached = await cacheValue(preset(), "CARGO_EXECUTABLE");
  if (cargoCached && !existsSync(cargoCached)) {
    stale.push(
      `The build tree still points at ${cargoCached}, which no longer exists.`,
    );
    needsReconfigure = true;
  }
  let kwinVersion: string | undefined;
  const kwinConfig = configs.get("KWin");
  if (kwinConfig) {
    const versionFile = Bun.file(
      path.join(path.dirname(kwinConfig), "KWinConfigVersion.cmake"),
    );
    if (await versionFile.exists())
      kwinVersion = /set\(PACKAGE_VERSION "([^"]*)"\)/.exec(
        await versionFile.text(),
      )?.[1];
  }
  const glassManifest = Bun.file(path.join(stateDir(), "glass.manifest"));
  const glassSo = (await glassManifest.exists())
    ? (await glassManifest.text())
        .split("\n")
        .find((line) => line.endsWith("/fluctusglass.so"))
    : undefined;
  const builtFor =
    glassSo && existsSync(glassSo)
      ? await effectKwinVersion(glassSo)
      : undefined;
  const glassOutdated = Boolean(
    builtFor && kwinVersion && builtFor !== kwinVersion,
  );
  if (glassOutdated) {
    stale.push(
      `The installed Fluctus Glass was built for KWin ${builtFor}, but KWin ${kwinVersion} is installed: KWin will not load it.`,
    );
  }

  // --- Verdict ---
  const toInstall = pm
    ? packagesFor(pm, [...report.missingRequired, ...report.missingGlass])
    : [];
  console.log();
  if (stale.length > 0) {
    for (const line of stale) console.log(`${yellow("!")} ${line}`);
    console.log();
  }

  const missingAny =
    report.missingRequired.length + report.missingGlass.length > 0;
  const steps: string[] = [];
  const hasCache = existsSync(path.join(buildDir(), "CMakeCache.txt"));
  if (missingAny) {
    steps.push(
      pm
        ? `${INSTALL[pm]} ${toInstall.join(" ")}`
        : "# Install the missing packages listed above with your package manager",
    );
    if (hasCache) steps.push("just reconfigure");
  } else if (needsReconfigure) steps.push("just reconfigure");
  if (
    report.missingRequired.length > 0 ||
    toInstall.length > 0 ||
    needsReconfigure
  )
    steps.push("just install");
  else if (glassOutdated) steps.push("just update");
  // A first install turns the effect on separately.
  const firstGlass = report.missingGlass.length === 0 && !glassSo;

  if (steps.length === 0) {
    console.log(`${green("All set.")} To build and install everything, run:`);
    console.log(`  ${bold("just install")}`);
    if (firstGlass) console.log(`  ${bold("just glass enable")}`);
    return 0;
  }
  if (firstGlass && report.missingRequired.length === 0)
    steps.push("just glass enable");

  if (report.missingRequired.length > 0)
    console.log(
      "Fluctus cannot build until the missing packages are installed. Run:",
    );
  else if (report.missingGlass.length > 0) {
    console.log(
      "Fluctus Dock and Fluctus Battery build as is; Fluctus Glass needs the packages above. Run:",
    );
  } else console.log("Run:");
  for (const step of steps) console.log(`  ${bold(step)}`);
  if (glassOutdated || (glassSo && report.missingGlass.length > 0)) {
    console.log(
      "Then log out and back in: KWin loads the new Fluctus Glass only at login.",
    );
  }
  return report.missingRequired.length === 0 ? 0 : 1;
}

if (import.meta.main) {
  await main(import.meta.path, async () => {
    linuxOnly("just doctor");
    process.exitCode = await doctor();
  });
}
