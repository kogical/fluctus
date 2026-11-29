// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later
//
// KWin script for bench.py: prints every dock window's frame geometry to KWin's journal.
// bench.py replaces __TOKEN__ with a per-run marker before loading it.
var windows = workspace.windowList();
for (var i = 0; i < windows.length; ++i) {
    var w = windows[i];
    if (w.dock) {
        var g = w.frameGeometry;
        print("__TOKEN__ " + g.x + " " + g.y + " " + g.width + " " + g.height);
    }
}
