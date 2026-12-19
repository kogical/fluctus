// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from "bun:test";

import { CHANGELOG_HEADER, draft, entry, notes, prepend } from "./changelog.ts";

test("entry sorts Conventional Commits into sections", () => {
  expect(entry({ subject: "feat(media): hide paused apps", body: "" })).toEqual(
    {
      section: "feat",
      line: "- **media:** hide paused apps",
    },
  );
  expect(entry({ subject: "fix: keep a margin", body: "" })?.line).toBe(
    "- keep a margin",
  );
  expect(entry({ subject: "feat(dock)!: new config", body: "" })?.section).toBe(
    "breaking",
  );
  expect(
    entry({ subject: "fix: x", body: "BREAKING CHANGE: y" })?.section,
  ).toBe("breaking");
  expect(entry({ subject: "docs: re-verify", body: "" })).toBeUndefined();
  expect(entry({ subject: 'Revert "feat: x"', body: "" })).toBeUndefined();
});

test("draft lists sections oldest first, and says when nothing changed for users", () => {
  const commits = [
    { subject: "fix(dock): second", body: "" },
    { subject: "chore: noise", body: "" },
    { subject: "feat: first", body: "" },
    { subject: "feat: zeroth", body: "" },
  ];
  expect(draft("1.0.0", "2026-12-19", commits)).toBe(
    "## 1.0.0 - 2026-12-19\n\n### Added\n\n- zeroth\n- first\n\n### Fixed\n\n- **dock:** second\n",
  );
  expect(
    draft("1.0.1", "2026-12-20", [{ subject: "docs: x", body: "" }]),
  ).toContain("No user-facing changes.");
});

test("prepend puts the newest release first, and notes reads one back", () => {
  const one = prepend(undefined, "## 1.0.0 - 2026-12-19\n\n- a\n");
  expect(one.startsWith(CHANGELOG_HEADER.trimEnd())).toBe(true);
  const two = prepend(one, "## 1.1.0 - 2026-12-20\n\n- b\n");
  expect(two.indexOf("## 1.1.0")).toBeLessThan(two.indexOf("## 1.0.0"));
  expect(notes(two, "1.1.0")).toBe("- b");
  expect(notes(two, "1.0.0")).toBe("- a");
  expect(notes(two, "2.0.0")).toBeUndefined();
});
