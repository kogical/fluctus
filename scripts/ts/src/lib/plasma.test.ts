// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from "bun:test";

import { restartMode } from "./plasma.ts";

test("restartMode takes both spellings just passes", () => {
  expect(restartMode("yes")).toBe("yes");
  expect(restartMode("restart=no")).toBe("no");
  expect(() => restartMode("maybe")).toThrow("restart must be ask, yes, no");
});
