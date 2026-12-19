// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from "bun:test";

import { parseCache } from "./cmake.ts";

test("parseCache reads KEY:TYPE=value lines", () => {
  const cache = parseCache(
    "# comment\n//help\nCARGO_EXECUTABLE:FILEPATH=/usr/bin/cargo\nFLUCTUS_GLASS_KWIN_VERSION:INTERNAL=6.8.4\nEMPTY:STRING=\n",
  );
  expect(cache).toEqual({
    CARGO_EXECUTABLE: "/usr/bin/cargo",
    FLUCTUS_GLASS_KWIN_VERSION: "6.8.4",
    EMPTY: "",
  });
});
