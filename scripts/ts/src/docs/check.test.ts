// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { afterAll, expect, test } from "bun:test";
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import os from "node:os";
import path from "node:path";

import { checkDocs } from "./check.ts";

const root = mkdtempSync(path.join(os.tmpdir(), "fluctus-docs-"));
afterAll(() => rmSync(root, { recursive: true, force: true }));

const write = (file: string, text: string) => {
  mkdirSync(path.dirname(path.join(root, file)), { recursive: true });
  writeFileSync(path.join(root, file), text);
};

test("checkDocs reports broken links, bad headers, unindexed files and stale covered paths", async () => {
  write("src/thing.ts", "x");
  write(
    "docs/README.md",
    "# Docs\n\nVerified: 2026-01-01\n\n- [a](a/good.md)\n- [b](a/bad.md)\n",
  );
  write(
    "docs/a/good.md",
    "# Good\n\nVerified: 2026-01-01 · Covers: `src/thing.ts`\n\nSee [docs](../README.md).\n",
  );
  write(
    "docs/a/bad.md",
    "# Bad\n\nno metadata\n\n[gone](missing.md) and [web](https://example.com)\n",
  );
  write(
    "docs/a/orphan.md",
    "# Orphan\n\nVerified: 2026-01-01 · Covers: `src/nope.ts`\n",
  );
  write("docs/a/image.png", "x");

  const r = await checkDocs(root, () => Promise.resolve("2026-02-01"));
  expect(r.files).toBe(4);
  expect(r.errors).toEqual([
    'docs/a/bad.md: must start with "# Title", a blank line, then "Verified: YYYY-MM-DD[ · Covers: ...]"',
    "docs/a/bad.md: broken link missing.md",
    "docs/a/image.png: only Markdown belongs in docs/",
    "docs/a/orphan.md: covered path `src/nope.ts` does not exist",
    "docs/a/orphan.md: not linked from docs/README.md",
  ]);
  expect(r.warnings).toEqual([
    "docs/a/good.md: `src/thing.ts` changed on 2026-02-01, after the doc was verified (2026-01-01)",
  ]);
});
