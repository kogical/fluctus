// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// KWin script for bench.ts: prints every dock window's frame geometry to KWin's journal.
// bench.ts replaces __TOKEN__ with a per-run marker before loading it.
/* global workspace */
for (const w of workspace.windowList()) {
  if (w.dock) {
    const g = w.frameGeometry;
    print(`__TOKEN__ ${g.x} ${g.y} ${g.width} ${g.height}`);
  }
}
