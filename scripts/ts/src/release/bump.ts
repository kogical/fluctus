// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Set the one Fluctus version everywhere it is written down. scintilla keeps its own version: it
// is a standalone crate, released on its own.
import path from "node:path";

/** A file holding the version, and how to set it there. */
interface Spot {
  file: string;
  set: (text: string, version: string) => string;
}

/** Replace the one match of `pattern` (whose first group precedes the version) with `version`. */
const one =
  (pattern: RegExp, format: (v: string) => string = (v) => v) =>
  (text: string, version: string): string => {
    const global = new RegExp(
      pattern.source,
      `${pattern.flags.replace("g", "")}g`,
    );
    const count = [...text.matchAll(global)].length;
    if (count !== 1)
      throw new Error(`expected one match of ${pattern} (found ${count})`);
    return text.replace(
      pattern,
      (_all, before: string) => `${before}${format(version)}`,
    );
  };

/** `"Version": "…"` inside KPlugin, added after `"Name"` the first time. */
function pluginVersion(text: string, version: string): string {
  if (/"Version": "[^"]*"/.test(text))
    return one(/("Version": ")[^"]*/)(text, version);
  // KPlugin's own Name, not an author's: the one at KPlugin's indentation.
  return one(/(\n {8}"Name": "[^"]*")/, (v) => `,\n        "Version": "${v}"`)(
    text,
    version,
  );
}

/** The crates that share the workspace's version; `--locked` builds fail when one is missed. */
const lockVersions = (text: string, version: string): string =>
  one(/(name = "particles"\nversion = ")[^"]+/)(
    one(/(name = "liquidglass"\nversion = ")[^"]+/)(text, version),
    version,
  );

export const SPOTS: readonly Spot[] = [
  {
    file: "CMakeLists.txt",
    set: one(/(project\(fluctus\s+VERSION )\d+\.\d+\.\d+/),
  },
  {
    file: "Cargo.toml",
    set: one(/(\[workspace\.package\]\nversion = ")[^"]+/),
  },
  { file: "Cargo.lock", set: lockVersions },
  { file: "flake.nix", set: one(/(pname = "fluctus";\n\s+version = ")[^"]+/) },
  { file: "packaging/arch/fluctus/PKGBUILD", set: one(/(^pkgver=).*/m) },
  {
    file: "packaging/arch/fluctus-git/PKGBUILD",
    set: one(/(^pkgver=).*/m, (v) => `${v}.r0.g0000000`),
  },
  ...["dock", "battery", "updater", "media"].map((name) => ({
    file: `extensions/${name}/package/metadata.json`,
    set: pluginVersion,
  })),
  { file: "extensions/glass/src/metadata.json", set: pluginVersion },
  {
    file: "extensions/particles/effect/src/metadata.json",
    set: pluginVersion,
  },
];

/** Write `version` into every spot under `root`; returns the files that changed. */
export async function bump(root: string, version: string): Promise<string[]> {
  const changed: string[] = [];
  for (const spot of SPOTS) {
    const file = path.join(root, spot.file);
    const before = await Bun.file(file).text();
    let after: string;
    try {
      after = spot.set(before, version);
    } catch (error) {
      throw new Error(
        `${spot.file}: ${error instanceof Error ? error.message : String(error)}`,
        { cause: error },
      );
    }
    if (after !== before) {
      await Bun.write(file, after);
      changed.push(spot.file);
    }
  }
  return changed;
}
