#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Cut a release in two steps, so the version bump goes through review like any other change.
//
// Usage: just release prepare <X.Y.Z>
//          Write the version everywhere (bump.ts) and draft its CHANGELOG.md section from the
//          Conventional Commits since the last release. Review, commit and open a pull request.
//        just release publish [--yes]
//          After that pull request is merged: on an up-to-date, clean main, tag vX.Y.Z, push the
//          tag and create the GitHub release with the changelog section as its notes. Asks
//          first unless --yes.
import path from "node:path";

import { $ } from "bun";

import { args, die, main, need, ROOT } from "../lib/cli.ts";
import { confirm, interactive } from "../lib/term.ts";
import { bump } from "./bump.ts";
import { type Commit, draft, notes, prepend } from "./changelog.ts";
import { projectVersion } from "./version.ts";

const CHANGELOG = path.join(ROOT, "CHANGELOG.md");

const git = (strings: TemplateStringsArray, ...values: string[]) =>
  $(strings, ...values)
    .cwd(ROOT)
    .quiet();

async function requireClean(): Promise<void> {
  if ((await git`git status --porcelain --untracked-files=no`.text()).trim()) {
    die("commit or stash your changes first");
  }
}

/** The newest release tag reachable from HEAD, or undefined before the first release. */
async function lastTag(): Promise<string | undefined> {
  const out =
    await git`git describe --tags --abbrev=0 --match ${"v[0-9]*"}`.nothrow();
  return out.exitCode === 0 ? out.text().trim() : undefined;
}

/** Non-merge commits since `since` (all of them when undefined), newest first. */
async function commitsSince(since: string | undefined): Promise<Commit[]> {
  const range = since ? `${since}..HEAD` : "HEAD";
  const log =
    await git`git log --no-merges --format=%s%x1f%b%x1e ${range}`.text();
  return log
    .split("\x1e")
    .map((record) => record.trim())
    .filter(Boolean)
    .map((record) => {
      const [subject = "", body = ""] = record.split("\x1f");
      return { subject, body };
    });
}

async function prepare(version: string): Promise<void> {
  if (!/^\d+\.\d+\.\d+$/.test(version))
    die(`'${version}' is not a version like 1.2.3`, 2);
  const current = await projectVersion();
  const since = await lastTag();
  // Before the first release the version in CMakeLists.txt was never published, so it may be reused.
  if (
    since
      ? Bun.semver.order(version, current) <= 0
      : Bun.semver.order(version, current) < 0
  ) {
    die(`${version} is not newer than the current version ${current}`, 2);
  }
  await requireClean();
  const changed = await bump(ROOT, version);
  const section = draft(
    version,
    new Date().toISOString().slice(0, 10),
    await commitsSince(since),
  );
  const file = Bun.file(CHANGELOG);
  await Bun.write(
    CHANGELOG,
    prepend((await file.exists()) ? await file.text() : undefined, section),
  );
  console.log(`Set ${version} in ${[...changed, "CHANGELOG.md"].join(", ")}.`);
  console.log(
    `Drafted CHANGELOG.md from the commits since ${since ?? "the start"}: edit it into release notes,`,
  );
  console.log(
    `then commit ("chore(release): ${version}") and open a pull request. After it is merged, run`,
  );
  console.log("  just release publish");
}

async function publish(yes: boolean): Promise<void> {
  need(["gh"], "the GitHub CLI");
  const version = await projectVersion();
  const tag = `v${version}`;
  if (
    (
      await git`git symbolic-ref --quiet --short HEAD`.nothrow().text()
    ).trim() !== "main"
  )
    die("switch to main first");
  await requireClean();
  await git`git fetch --tags origin main`;
  if (
    (await git`git rev-parse HEAD`.text()) !==
    (await git`git rev-parse origin/main`.text())
  ) {
    die("main is not the same as origin/main: pull (or push) first");
  }
  if (
    (await git`git rev-parse --verify --quiet ${`refs/tags/${tag}`}`.nothrow())
      .exitCode === 0
  ) {
    die(`${tag} already exists`);
  }
  const body = notes(await Bun.file(CHANGELOG).text(), version);
  if (!body)
    die(
      `CHANGELOG.md has no section for ${version}: run just release prepare ${version} first`,
    );
  console.log(`Release notes for ${tag}:\n\n${body}\n`);
  if (!yes) {
    if (!interactive()) die("pass --yes to publish without asking");
    if (!confirm(`Tag ${tag}, push it and create the GitHub release?`))
      die("nothing published");
  }
  await git`git tag --annotate ${tag} --message ${`Fluctus ${version}`}`;
  await $`git push origin ${tag}`.cwd(ROOT);
  const title = `Fluctus ${version}`;
  await $`gh release create ${tag} --verify-tag --title ${title} --notes-file - < ${new Response(body)}`.cwd(
    ROOT,
  );
}

if (import.meta.main) {
  await main(import.meta.path, async () => {
    const a = args({ yes: { type: "boolean" } });
    const [verb, version] = a.positionals;
    if (verb === "prepare" && version) await prepare(version);
    else if (verb === "publish") await publish(a.options.yes === true);
    else
      die(
        "usage: just release prepare <X.Y.Z> | just release publish [--yes]",
        2,
      );
  });
}
