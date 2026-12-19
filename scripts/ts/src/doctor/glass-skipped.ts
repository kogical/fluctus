// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Explain why Fluctus Glass was not built, from the reason extensions/glass/CMakeLists.txt
// recorded in the CMake cache, and warn when an older build is still installed: KWin refuses to
// load an effect built for another KWin version, so after a KWin upgrade the glass silently
// disappears.
import path from "node:path";

import { cacheValue } from "../lib/cmake.ts";
import { stateDir } from "../lib/paths.ts";
import { boldYellow, warn } from "../lib/term.ts";

export async function glassSkipped(p: string): Promise<void> {
  const reason =
    (await cacheValue(p, "FLUCTUS_GLASS_SKIP_REASON")) ||
    "CMake did not find what it needs.";
  warn(`${boldYellow("Skipped Fluctus Glass:", "stderr")} ${reason}`);
  if (await Bun.file(path.join(stateDir(), "glass.manifest")).exists()) {
    warn(
      "  Your installed Fluctus Glass was built for an older KWin and will not load until it is rebuilt.",
    );
  }
  warn(
    "  Run 'just doctor' to see what to install, then 'just reconfigure' and install again.",
  );
}
