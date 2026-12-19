// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from "bun:test";

import { migrated } from "./dock-migrate.ts";

test("migrated moves only exact legacy applet lines", () => {
  const config =
    "[Containments][1][Applets][2]\nplugin=com.kogical.fluctus\nplugin=com.kogical.fluctus.battery\n";
  expect(migrated(config)).toBe(
    "[Containments][1][Applets][2]\nplugin=com.kogical.fluctus.dock\nplugin=com.kogical.fluctus.battery\n",
  );
  expect(migrated("plugin=com.kogical.fluctus.dock\n")).toBeUndefined();
});
