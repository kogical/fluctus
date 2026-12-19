#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Check docs/ against the rules in docs/WRITING.md: size limits, the metadata line, relative
// links, the README index, and (as warnings) docs whose covered paths changed after their
// "Verified" date. Ported from the docs-rebuild skill's docs-check.py (github.com/kogical/skills).
//
// Usage: bun src/docs/check.ts [repo root]   (default: this repository)
import { existsSync } from "node:fs";
import path from "node:path";

import { $ } from "bun";

import { args, die, main, ROOT } from "../lib/cli.ts";

export const MAX_FILE_LINES = 100;
/** Total for the whole docs/ folder: roughly 1.3x its size after the rebuild. */
export const MAX_TOTAL_LINES = 1250;
const META = /^Verified: (\d{4}-\d{2}-\d{2})(?: · Covers: (.+))?$/;

export interface Result {
  files: number;
  lines: number;
  errors: string[];
  warnings: string[];
}

/**
 * The date of the last commit that changed `file` (or anything under it), as YYYY-MM-DD, or ''
 * outside git. A commit that only moved a file does not count: the content a doc describes is
 * unchanged by a move.
 */
type LastChanged = (file: string) => Promise<string>;

/** The newest date each path was added, modified or deleted, from one pass over the history. */
async function changeDates(root: string): Promise<Map<string, string>> {
  // A shallow clone (CI's checkout) has no history to date changes by: skip the stale check.
  const shallow = await $`git rev-parse --is-shallow-repository`
    .cwd(root)
    .nothrow()
    .quiet()
    .text();
  if (shallow.trim() === "true") {
    console.log("docs-check: shallow clone, so stale docs aren't checked");
    return new Map();
  }
  const log =
    await $`git log --format=@%cs --name-status --find-renames=100% --no-merges`
      .cwd(root)
      .nothrow()
      .quiet()
      .text();
  const dates = new Map<string, string>();
  let date = "";
  for (const line of log.split("\n")) {
    if (line.startsWith("@")) date = line.slice(1);
    else if (line && !line.startsWith("R100")) {
      for (const file of line.split("\t").slice(1))
        if (!dates.has(file)) dates.set(file, date);
    }
  }
  return dates;
}

const gitLastChanged = (root: string): LastChanged => {
  const dates = changeDates(root);
  return async (covered) => {
    let newest = "";
    for (const [file, date] of await dates) {
      if (
        (file === covered ||
          file.startsWith(`${covered.replace(/\/$/, "")}/`)) &&
        date > newest
      )
        newest = date;
    }
    return newest;
  };
};

/** Check one docs file; `index` is docs/README.md, `docs` the docs folder. */
export async function checkFile(
  root: string,
  file: string,
  text: string,
  index: string,
  lastChanged: LastChanged,
): Promise<{ lines: number; errors: string[]; warnings: string[] }> {
  const docs = path.join(root, "docs");
  const rel = path.relative(root, file);
  const errors: string[] = [];
  const warnings: string[] = [];
  const lines = text.replace(/\n+$/, "").split("\n");

  if (lines.length > MAX_FILE_LINES)
    errors.push(`${rel}: ${lines.length} lines (max ${MAX_FILE_LINES})`);

  // Header: "# Title", blank, metadata line.
  const meta = lines[0]?.startsWith("# ") ? META.exec(lines[2] ?? "") : null;
  if (!meta) {
    errors.push(
      `${rel}: must start with "# Title", a blank line, then "Verified: YYYY-MM-DD[ · Covers: ...]"`,
    );
  } else {
    const verified = meta[1] ?? "";
    for (const [, covered = ""] of (meta[2] ?? "").matchAll(/`([^`]+)`/g)) {
      if (!existsSync(path.join(root, covered))) {
        errors.push(`${rel}: covered path \`${covered}\` does not exist`);
        continue;
      }
      const changed = await lastChanged(covered);
      if (changed && changed > verified) {
        warnings.push(
          `${rel}: \`${covered}\` changed on ${changed}, after the doc was verified (${verified})`,
        );
      }
    }
  }

  // Relative links must resolve (anchors and external links are not checked).
  for (const [, target = ""] of text.matchAll(/\]\(([^)\s]+)\)/g)) {
    const linked = target.split("#")[0] ?? "";
    if (
      linked &&
      !/^[a-z]+:/i.test(linked) &&
      !existsSync(path.join(path.dirname(file), linked))
    ) {
      errors.push(`${rel}: broken link ${target}`);
    }
  }

  // Every doc is reachable from the index.
  const fromIndex = path.relative(docs, file);
  if (fromIndex !== "README.md" && !index.includes(`(${fromIndex})`))
    errors.push(`${rel}: not linked from docs/README.md`);

  return { lines: lines.length, errors, warnings };
}

export async function checkDocs(
  root: string,
  lastChanged: LastChanged = gitLastChanged(root),
): Promise<Result> {
  const docs = path.join(root, "docs");
  const indexFile = Bun.file(path.join(docs, "README.md"));
  if (!(await indexFile.exists()))
    die(`${path.relative(root, docs)}/README.md not found`);
  const index = await indexFile.text();

  const result: Result = { files: 0, lines: 0, errors: [], warnings: [] };
  const all = [
    ...new Bun.Glob("**/*").scanSync({
      cwd: docs,
      absolute: true,
      onlyFiles: true,
      dot: true,
    }),
  ].toSorted();
  for (const file of all) {
    if (!file.endsWith(".md")) {
      result.errors.push(
        `${path.relative(root, file)}: only Markdown belongs in docs/`,
      );
      continue;
    }
    const checked = await checkFile(
      root,
      file,
      await Bun.file(file).text(),
      index,
      lastChanged,
    );
    result.files++;
    result.lines += checked.lines;
    result.errors.push(...checked.errors);
    result.warnings.push(...checked.warnings);
  }
  if (result.lines > MAX_TOTAL_LINES)
    result.errors.push(
      `docs/: ${result.lines} lines in total (max ${MAX_TOTAL_LINES})`,
    );
  return result;
}

if (import.meta.main) {
  await main(import.meta.path, async () => {
    const root = path.resolve(args({}).positionals[0] ?? ROOT);
    const r = await checkDocs(root);
    for (const w of r.warnings) console.error(`warning: ${w}`);
    for (const e of r.errors) console.error(`error: ${e}`);
    console.log(
      `docs-check: ${r.files} files, ${r.lines}/${MAX_TOTAL_LINES} lines, ${r.errors.length} errors, ${r.warnings.length} stale warnings`,
    );
    process.exitCode = r.errors.length > 0 ? 1 : 0;
  });
}
