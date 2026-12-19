// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Draft a CHANGELOG.md section from Conventional Commits subjects (`feat(dock): …`). Features,
// fixes and performance work are listed; everything else (docs, chores, refactors) is left out,
// and breaking changes (`feat!:` or a `BREAKING CHANGE:` footer) get their own list first.

export interface Commit {
  subject: string;
  body: string;
}

const SECTIONS = [
  ["breaking", "Breaking changes"],
  ["feat", "Added"],
  ["fix", "Fixed"],
  ["perf", "Faster"],
] as const;

type Section = (typeof SECTIONS)[number][0];

const CONVENTIONAL =
  /^(?<type>[a-z]+)(?:\((?<scope>[^)]+)\))?(?<bang>!)?: (?<text>.+)$/;

/** Which section a commit belongs to and how it reads there, or undefined to leave it out. */
export function entry(
  commit: Commit,
): { section: Section; line: string } | undefined {
  const match = CONVENTIONAL.exec(commit.subject.trim());
  if (!match?.groups) return undefined;
  const { type = "", scope, bang, text = "" } = match.groups;
  const breaking =
    bang !== undefined || /^BREAKING[ -]CHANGE:/m.test(commit.body);
  const section = breaking
    ? "breaking"
    : SECTIONS.find(([key]) => key === type)?.[0];
  if (!section) return undefined;
  return { section, line: `- ${scope ? `**${scope}:** ` : ""}${text}` };
}

/** The section for `version`, released on `date` (YYYY-MM-DD), from newest-first commits. */
export function draft(
  version: string,
  date: string,
  commits: readonly Commit[],
): string {
  const lines = new Map<Section, string[]>();
  for (const commit of commits.toReversed()) {
    const e = entry(commit);
    if (e) lines.set(e.section, [...(lines.get(e.section) ?? []), e.line]);
  }
  const out = [`## ${version} - ${date}`, ""];
  for (const [key, title] of SECTIONS) {
    const list = lines.get(key);
    if (list) out.push(`### ${title}`, "", ...list, "");
  }
  if (lines.size === 0) out.push("No user-facing changes.", "");
  return out.join("\n");
}

export const CHANGELOG_HEADER =
  "# Changelog\n\nEvery release of Fluctus, newest first. Versions follow [Semantic Versioning](https://semver.org).\n";

/** Insert `section` above the newest release in `changelog` (or start a new changelog). */
export function prepend(
  changelog: string | undefined,
  section: string,
): string {
  const base = changelog ?? CHANGELOG_HEADER;
  const at = base.indexOf("\n## ");
  return at < 0
    ? `${base.trimEnd()}\n\n${section}`
    : `${base.slice(0, at + 1)}${section}\n${base.slice(at + 1)}`;
}

/** The body of the section for `version` (without its heading), for release notes. */
export function notes(changelog: string, version: string): string | undefined {
  const start = changelog.indexOf(`\n## ${version} `);
  if (start < 0) return undefined;
  const body = changelog.slice(changelog.indexOf("\n", start + 1) + 1);
  const end = body.indexOf("\n## ");
  return (end < 0 ? body : body.slice(0, end)).trim();
}
