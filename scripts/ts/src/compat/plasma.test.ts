// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from "bun:test";

import { newestStable, problems, withUntested } from "./plasma.ts";

test("newestStable skips betas and release candidates", () => {
  expect(
    newestStable(["v6.8.90", "v6.8.80", "v6.8.4", "v6.10.0", "v6.9.2"]),
  ).toBe("6.10.0");
  expect(newestStable(["v6.7.91", "v6.7.6"])).toBe("6.7.6");
  expect(newestStable(["v6.8.80", "nightly"])).toBeUndefined();
});

test("problems accepts tested entries and rejects untested ones", () => {
  const works = {
    plasma: "6.8.4",
    status: "works",
    fluctus: "0.3.0",
    tested: "2026-12-19",
  };
  expect(problems({ plasma: [works] })).toEqual([]);
  expect(problems({ plasma: [works, works] })).toEqual([
    "plasma[1]: 6.8.4 is listed twice",
  ]);
  expect(
    problems({ plasma: [{ ...works, status: "untested", tested: null }] }),
  ).toEqual([
    'plasma[0]: Plasma 6.8.4 is untested: test it, then set "status" and "tested"',
  ]);
  expect(problems({ plasma: [{ ...works, tested: "soon" }] })).toEqual([
    'plasma[0]: "tested" must be YYYY-MM-DD',
  ]);
  expect(problems([])).toEqual(['expected an object with a "plasma" array']);
});

test("withUntested puts the new release first, once", () => {
  const compat = {
    plasma: [
      {
        plasma: "6.8.4",
        status: "works" as const,
        fluctus: "0.3.0",
        tested: "2026-12-19",
      },
    ],
  };
  const next = withUntested(compat, "6.9.0", "0.3.0+2.gabc1234");
  expect(next.plasma.map((e) => `${e.plasma} ${e.status}`)).toEqual([
    "6.9.0 untested",
    "6.8.4 works",
  ]);
  expect(withUntested(next, "6.9.0", "0.3.0").plasma).toHaveLength(2);
});
