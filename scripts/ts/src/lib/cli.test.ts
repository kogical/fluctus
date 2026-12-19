// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from "bun:test";

import { args } from "./cli.ts";

test("args accepts --name value, --name=value and name=value", () => {
  const spec = {
    restart: { type: "string" as const },
    yes: { type: "boolean" as const },
  };
  expect(args(spec, ["update", "restart=yes"]).options.restart).toBe("yes");
  expect(args(spec, ["--restart", "no", "dock"]).options.restart).toBe("no");
  expect(args(spec, ["--restart=ask", "--yes"]).options).toMatchObject({
    restart: "ask",
    yes: true,
  });
  // Unknown name=value stays a positional (an app id, a path with '=').
  expect(args(spec, ["org.kde.dolphin", "x=1"]).positionals).toEqual([
    "org.kde.dolphin",
    "x=1",
  ]);
});
