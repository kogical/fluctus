// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from "bun:test";

import { fromDescribe } from "./version.ts";

test("fromDescribe turns git describe into a version", () => {
  expect(fromDescribe("v0.3.0-0-gabc1234")).toBe("0.3.0");
  expect(fromDescribe("v0.3.0-4-gabc1234\n")).toBe("0.3.0+4.gabc1234");
  expect(fromDescribe("v0.3.0-0-gabc1234-dirty")).toBe(
    "0.3.0+0.gabc1234.dirty",
  );
  expect(fromDescribe("nightly-1-gabc1234")).toBeUndefined();
});
