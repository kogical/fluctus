#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The Plasma releases Fluctus was tested on, in compat/plasma.json.
//
// Usage: just compat latest
//          Print the newest stable Plasma release.
//        just compat check
//          Validate compat/plasma.json; untested entries fail. Part of `just lint`.
//        just compat propose [--dry-run]
//          For CI: when the newest Plasma release isn't listed, open (or replace) the one pull
//          request on branch bot/plasma-compat that adds it as untested. A person tests it, fills
//          in "status" and "tested", and merges. Releases that come out while it waits replace it,
//          so it never lists more than the newest one.
import { $ } from "bun";

import { args, die, main, need, ROOT } from "../lib/cli.ts";
import { checkoutVersion } from "../release/version.ts";
import {
  COMPAT_FILE,
  type Compat,
  latestPlasma,
  listed,
  problems,
  serialize,
  withUntested,
} from "./plasma.ts";

const BRANCH = "bot/plasma-compat";

const git = (strings: TemplateStringsArray, ...values: string[]) =>
  $(strings, ...values)
    .cwd(ROOT)
    .quiet();

async function load(text?: string): Promise<Compat> {
  const data: unknown = JSON.parse(
    text ?? (await Bun.file(COMPAT_FILE).text()),
  );
  const found = problems(data).filter((p) => !p.includes("is untested"));
  if (found.length > 0) die(`compat/plasma.json: ${found.join("; ")}`);
  // UNSAFE-CAST(compat): problems() checked every field just above. Remove if Compat grows a field
  // that problems() doesn't check.
  // eslint-disable-next-line typescript/no-unsafe-type-assertion
  return data as Compat;
}

async function check(): Promise<void> {
  const found = problems(JSON.parse(await Bun.file(COMPAT_FILE).text()));
  if (found.length > 0)
    die(found.map((p) => `compat/plasma.json: ${p}`).join("\n"));
  console.log("compat/plasma.json: ok");
}

const body = (
  plasma: string,
) => `Plasma ${plasma} is out and isn't in \`compat/plasma.json\` yet.

To merge this:

1. Update to Plasma ${plasma}, check out this branch and run \`just update\`, then use the dock, battery, updater and media widgets and the glass effect (log out and in for the effect).
2. In \`compat/plasma.json\`, set \`"status"\` to \`"works"\` or \`"broken"\`, \`"tested"\` to today's date, \`"fluctus"\` to what \`just version\` printed, and \`"notes"\` for anything broken. Push that here; \`just lint\` fails while it says \`"untested"\`.
3. Merge.

If a newer Plasma comes out first, this pull request is replaced by one for that release.

Opened by \`.github/workflows/compat.yml\` (\`just compat propose\`).`;

async function propose(dryRun: boolean): Promise<void> {
  const plasma = await latestPlasma();
  if (listed(await load(), plasma)) {
    console.log(`Plasma ${plasma} is already in compat/plasma.json.`);
    return;
  }
  const title = `compat: Plasma ${plasma}`;
  // The pull request for this release may already be open, with a person's edits on it.
  if (
    (await git`git fetch --quiet origin ${BRANCH}`.nothrow()).exitCode === 0
  ) {
    const theirs =
      await git`git show ${`origin/${BRANCH}:compat/plasma.json`}`.nothrow();
    if (theirs.exitCode === 0 && listed(await load(theirs.text()), plasma)) {
      console.log(`${BRANCH} already proposes Plasma ${plasma}.`);
      return;
    }
  }
  need(["gh"]);
  const prs: unknown = JSON.parse(
    await $`gh pr list --head ${BRANCH} --state all --json title,state`
      .cwd(ROOT)
      .text(),
  );
  const closed = Array.isArray(prs)
    ? prs.some(
        (p: unknown) =>
          Reflect.get(Object(p), "title") === title &&
          Reflect.get(Object(p), "state") === "CLOSED",
      )
    : false;
  if (closed) {
    console.log(
      `A pull request for Plasma ${plasma} was closed without merging; leaving it.`,
    );
    return;
  }
  const next = withUntested(await load(), plasma, await checkoutVersion());
  console.log(`Proposing Plasma ${plasma}.`);
  if (dryRun) {
    console.log(serialize(next));
    return;
  }
  await git`git switch --force-create ${BRANCH}`;
  await Bun.write(COMPAT_FILE, serialize(next));
  await git`git commit --quiet --message ${title} -- compat/plasma.json`;
  await git`git push --force origin ${BRANCH}`;
  const open = Array.isArray(prs)
    ? prs.some((p: unknown) => Reflect.get(Object(p), "state") === "OPEN")
    : false;
  if (open)
    await $`gh pr edit ${BRANCH} --title ${title} --body ${body(plasma)}`.cwd(
      ROOT,
    );
  else
    await $`gh pr create --head ${BRANCH} --base main --title ${title} --body ${body(plasma)}`.cwd(
      ROOT,
    );
}

if (import.meta.main) {
  await main(import.meta.path, async () => {
    const a = args({ "dry-run": { type: "boolean" } });
    const [verb] = a.positionals;
    if (verb === "latest") console.log(await latestPlasma());
    else if (verb === "check") await check();
    else if (verb === "propose") await propose(a.options["dry-run"] === true);
    else die("usage: just compat latest | check | propose [--dry-run]", 2);
  });
}
