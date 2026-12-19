// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from "bun:test";

import { opticalGrid } from "./backdrops.ts";

test("the optical grid backdrop is 1280×800 with its bars in place", () => {
  const grid = opticalGrid();
  expect([grid.width, grid.height]).toEqual([1280, 800]);
  const at = (x: number, y: number) => [
    ...grid.data.subarray((y * 1280 + x) * 3, (y * 1280 + x) * 3 + 3),
  ];
  expect(at(700, 112)).toEqual([240, 235, 210]);
  expect(at(700, 108)).toEqual([250, 250, 255]);
});
