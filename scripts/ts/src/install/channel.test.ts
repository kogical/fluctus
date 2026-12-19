// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from "bun:test";

import { newestRelease } from "./channel.ts";

test("newestRelease compares versions, not strings, and skips pre-releases", () => {
  expect(newestRelease(["v0.9.0", "v0.10.0", "v1.0.0-rc.1", "other"])).toBe(
    "v0.10.0",
  );
  expect(newestRelease([])).toBeUndefined();
});
