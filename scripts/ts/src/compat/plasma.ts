// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// compat/plasma.json: the Plasma releases someone ran Fluctus on, and what they found.
import path from "node:path";

import { $ } from "bun";

import { need, ROOT } from "../lib/cli.ts";

export const COMPAT_FILE = path.join(ROOT, "compat", "plasma.json");

/** KDE's official GitHub mirror of plasma-workspace (invent.kde.org intermittently 403s CI runners). */
const REPO_URL = "https://github.com/KDE/plasma-workspace.git";

export const STATUSES = ["works", "broken", "untested"] as const;
export type Status = (typeof STATUSES)[number];

export interface Entry {
  /** A Plasma release, X.Y.Z. */
  plasma: string;
  status: Status;
  /** The Fluctus version it was tested with (`just version`). */
  fluctus: string;
  /** YYYY-MM-DD, or null while untested. */
  tested: string | null;
  notes?: string;
}

export interface Compat {
  plasma: Entry[];
}

/**
 * The newest stable release among plasma-workspace tags. Betas count up from .80 (6.8.80 is the
 * first 6.9 beta, 6.8.90 the release candidate), so a patch number of 80 or more is skipped.
 */
export function newestStable(tags: readonly string[]): string | undefined {
  const stable = tags
    .map((t) => /^v(\d+)\.(\d+)\.(\d+)$/.exec(t.trim()))
    .filter((m) => m !== null && Number(m[3]) < 80)
    .map((m) => `${m?.[1]}.${m?.[2]}.${m?.[3]}`);
  return stable.toSorted((a, b) => Bun.semver.order(b, a))[0];
}

/** Tag names from `git ls-remote --tags --refs` output. */
export function lsRemoteTags(output: string): string[] {
  return output
    .split(/\r?\n/)
    .map((line) => line.split("\t")[1]?.trim() ?? "")
    .filter((ref) => ref.startsWith("refs/tags/"))
    .map((ref) => ref.slice("refs/tags/".length));
}

export async function latestPlasma(): Promise<string> {
  need(["git"]);
  const result = await $`git ls-remote --tags --refs ${REPO_URL}`
    .env({ ...process.env, GIT_TERMINAL_PROMPT: "0" })
    .nothrow()
    .quiet();
  if (result.exitCode !== 0) {
    const detail = result.stderr.toString().trim();
    throw new Error(
      detail
        ? `git ls-remote ${REPO_URL} failed: ${detail}`
        : `git ls-remote ${REPO_URL} exited with ${result.exitCode}`,
    );
  }
  const newest = newestStable(lsRemoteTags(result.text()));
  if (newest === undefined) throw new Error("no stable Plasma tag found");
  return newest;
}

/** Every problem with the file's contents; empty when it is valid. */
export function problems(data: unknown): string[] {
  if (
    typeof data !== "object" ||
    data === null ||
    !("plasma" in data) ||
    !Array.isArray(data.plasma)
  )
    return ['expected an object with a "plasma" array'];
  const out: string[] = [];
  const seen = new Set<string>();
  const items: unknown[] = data.plasma;
  for (const [i, e] of items.entries()) {
    const at = `plasma[${i}]`;
    if (typeof e !== "object" || e === null) {
      out.push(`${at}: not an object`);
      continue;
    }
    const r = {
      plasma: Reflect.get(e, "plasma") as unknown,
      status: Reflect.get(e, "status") as unknown,
      fluctus: Reflect.get(e, "fluctus") as unknown,
      tested: Reflect.get(e, "tested") as unknown,
      notes: Reflect.get(e, "notes") as unknown,
    };
    if (typeof r.plasma !== "string" || !/^\d+\.\d+\.\d+$/.test(r.plasma))
      out.push(`${at}: "plasma" must be X.Y.Z`);
    else if (seen.has(r.plasma)) out.push(`${at}: ${r.plasma} is listed twice`);
    else seen.add(r.plasma);
    if (!STATUSES.some((s) => s === r.status))
      out.push(`${at}: "status" must be ${STATUSES.join(", ")}`);
    else if (r.status === "untested")
      out.push(
        `${at}: Plasma ${String(r.plasma)} is untested: test it, then set "status" and "tested"`,
      );
    else if (
      typeof r.tested !== "string" ||
      !/^\d{4}-\d{2}-\d{2}$/.test(r.tested)
    )
      out.push(`${at}: "tested" must be YYYY-MM-DD`);
    if (typeof r.fluctus !== "string" || r.fluctus === "")
      out.push(`${at}: "fluctus" must name the version tested`);
    if (r.notes !== undefined && typeof r.notes !== "string")
      out.push(`${at}: "notes" must be a string`);
  }
  return out;
}

/** The file with an untested entry for `plasma` first, newest on top. */
export function withUntested(
  compat: Compat,
  plasma: string,
  fluctus: string,
): Compat {
  const entry: Entry = { plasma, status: "untested", fluctus, tested: null };
  return {
    ...compat,
    plasma: [entry, ...compat.plasma.filter((e) => e.plasma !== plasma)],
  };
}

export const listed = (compat: Compat, plasma: string): boolean =>
  compat.plasma.some((e) => e.plasma === plasma);

export const serialize = (compat: Compat): string =>
  `${JSON.stringify(compat, null, 2)}\n`;
