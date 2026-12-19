#!/usr/bin/env bun
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Open an installed applet in its own window, outside any panel.
//
// Usage: bun src/plasma/preview.ts dock|battery|updater|media
import { $ } from "bun";

import { args, die, main, need, linuxOnly } from "../lib/cli.ts";
import { APPLETS, COMPONENTS, isApplet } from "../lib/components.ts";

await main(import.meta.path, async () => {
  linuxOnly("Previewing an applet");
  const name = args({}).positionals[0] ?? "";
  if (!isApplet(name)) die(`preview works on ${APPLETS.join(", ")}`, 2);
  const { applet } = COMPONENTS[name];
  need(["plasmawindowed"], "part of plasma-workspace");
  await $`plasmawindowed ${applet}`;
});
