// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Update channels for `just update`. `stable` follows the newest release tag (vX.Y.Z), or `main`
// until the first release; `main` follows the main branch. The choice is saved in the state
// directory. Only a checkout that `just update` itself put somewhere is moved: one on `main`, or
// detached at a release tag, with no local changes. Anything else is rebuilt as it is.
import { existsSync, mkdirSync } from "node:fs";
import path from "node:path";

import { $ } from "bun";

import { ROOT } from "../lib/cli.ts";
import { stateDir } from "../lib/paths.ts";
import { warn } from "../lib/term.ts";

export const CHANNELS = ["stable", "main"] as const;
export type Channel = (typeof CHANNELS)[number];

const isChannel = (value: string): value is Channel =>
  CHANNELS.some((c) => c === value);

const channelFile = (): string => path.join(stateDir(), "channel");

/** The saved channel (`stable` when none is saved). */
export async function savedChannel(): Promise<Channel> {
  const file = Bun.file(channelFile());
  const saved = (await file.exists()) ? (await file.text()).trim() : "";
  return isChannel(saved) ? saved : "stable";
}

export async function saveChannel(channel: Channel): Promise<void> {
  mkdirSync(stateDir(), { recursive: true });
  await Bun.write(channelFile(), `${channel}\n`);
}

/** The newest `vX.Y.Z` tag (pre-releases excluded), or undefined when there is none. */
export function newestRelease(tags: readonly string[]): string | undefined {
  return tags
    .filter((tag) => /^v\d+\.\d+\.\d+$/.test(tag))
    .toSorted((a, b) => Bun.semver.order(b.slice(1), a.slice(1)))
    .at(0);
}

const git = (strings: TemplateStringsArray, ...values: (string | string[])[]) =>
  $(strings, ...values)
    .cwd(ROOT)
    .nothrow()
    .quiet();

/** Where the checkout is: the branch it is on, or the release tag HEAD is detached at. */
async function position(): Promise<{
  branch: string;
  tag: string;
  dirty: boolean;
}> {
  const branch = (
    await git`git symbolic-ref --quiet --short HEAD`.text()
  ).trim();
  const tag = branch
    ? ""
    : (
        await git`git describe --tags --exact-match --match ${"v[0-9]*"} HEAD`.text()
      ).trim();
  const dirty =
    (await git`git status --porcelain --untracked-files=no`.text()).trim() !==
    "";
  return { branch, tag, dirty };
}

/**
 * Move the checkout to the head of `channel`. Returns true when HEAD changed, so the caller can
 * run the update again with the new scripts.
 */
export async function follow(channel: Channel): Promise<boolean> {
  if (!existsSync(path.join(ROOT, ".git"))) return false;
  const here = await position();
  const movable =
    !here.dirty &&
    (here.branch === "main" || (here.branch === "" && here.tag !== ""));
  if (!movable) {
    const where = here.branch
      ? `branch ${here.branch}`
      : here.tag
        ? `tag ${here.tag}`
        : "a detached HEAD";
    warn(
      `Not following the ${channel} channel: the checkout is on ${where}${here.dirty ? " with local changes" : ""}. Rebuilding it as it is.`,
    );
    return false;
  }
  const before = (await git`git rev-parse HEAD`.text()).trim();
  if ((await git`git fetch --tags --force origin main`).exitCode !== 0) {
    warn("Couldn't reach origin; rebuilding the current checkout.");
    return false;
  }
  const tags = (await git`git tag --list ${"v*"}`.text())
    .split("\n")
    .filter(Boolean);
  const release = channel === "stable" ? newestRelease(tags) : undefined;
  if (release) {
    if (
      (await git`git -c advice.detachedHead=false checkout --detach ${release}`)
        .exitCode !== 0
    ) {
      warn(`Couldn't check out ${release}; rebuilding the current checkout.`);
      return false;
    }
  } else {
    if (here.branch !== "main") await git`git checkout main`;
    if ((await git`git merge --ff-only origin/main`).exitCode !== 0) {
      warn(
        "main has local commits that origin/main lacks; rebuilding it as it is.",
      );
      return false;
    }
  }
  const after = (await git`git rev-parse HEAD`.text()).trim();
  const target = release ?? "main";
  console.log(
    after === before
      ? `Already on the newest ${target}.`
      : `Moved to ${target} (${after.slice(0, 7)}).`,
  );
  return after !== before;
}
