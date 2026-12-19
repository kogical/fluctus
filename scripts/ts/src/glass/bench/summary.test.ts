// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from "bun:test";

import { median, summarize } from "./summary.ts";

test("median of odd and even counts", () => {
  expect(median([3, 1, 2])).toBe(2);
  expect(median([4, 1, 3, 2])).toBe(2.5);
});

test("summarize compares glass on and off per scenario", () => {
  const rows = [
    { scenario: "idle", glass: false, kwin_cpu_pct: 1, gpu_util_pct: null },
    { scenario: "idle", glass: true, kwin_cpu_pct: 3, gpu_util_pct: null },
    { scenario: "idle", glass: false, kwin_cpu_pct: 2, gpu_util_pct: null },
    { scenario: "idle", glass: true, kwin_cpu_pct: 5, gpu_util_pct: null },
  ];
  const table = summarize(rows, ["idle", "drag"]);
  expect(table).toContain("idle  (median of 2 runs each");
  expect(table).toContain("kwin CPU %");
  expect(table).toMatch(
    /1\.5 \(1\.0\.\.2\.0\)\s+4\.0 \(3\.0\.\.5\.0\)\s+\+2\.5/,
  );
  expect(table).not.toContain("GPU util");
  expect(table).not.toContain("drag");
});
