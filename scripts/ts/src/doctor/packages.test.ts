// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import { expect, test } from "bun:test";

import { packagesFor } from "./packages.ts";

test("packagesFor names each package once", () => {
  expect(packagesFor("pacman", ["Qt6Core", "Qt6Gui", "KWin"])).toEqual([
    "qt6-base",
    "kwin",
  ]);
  expect(packagesFor("apt", ["KF6KIO"])).toEqual(["libkf6kio-dev"]);
  expect(packagesFor("dnf", ["KF6KIO"])).toEqual(["kf6-kio-devel"]);
});
