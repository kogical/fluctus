// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later
//
// KWin declarative script for bench.py: sweeps the "fluctusbench-drag" window in a Lissajous path
// that passes behind the dock, so the glass has to follow a moving backdrop every frame.
import QtQuick
import org.kde.kwin

Item {
    id: root

    property var target: null
    property var dock: null
    property real t: 0

    function find() {
        const windows = Workspace.windows;
        for (let i = 0; i < windows.length; ++i) {
            const w = windows[i];
            if (!root.target && w.caption.indexOf("fluctusbench-drag") >= 0) {
                root.target = w;
            }
            // The widest dock on the same output wins (the Fluctus Dock rather than a thin top bar).
            if (w.dock && (!root.dock || w.frameGeometry.height > root.dock.frameGeometry.height)) {
                root.dock = w;
            }
        }
    }

    Timer {
        interval: 16
        repeat: true
        running: true
        onTriggered: {
            if (!root.target || !root.dock) {
                root.find();
                if (!root.target || !root.dock) {
                    return;
                }
            }
            root.t += 0.016;
            const d = root.dock.frameGeometry;
            const g = root.target.frameGeometry;
            const cx = d.x + d.width / 2 - g.width / 2;
            const bottom = d.y + d.height - g.height;
            root.target.frameGeometry = Qt.rect(
                cx + 420 * Math.sin(root.t),
                bottom - 120 + 120 * Math.sin(root.t * 1.37),
                g.width,
                g.height);
        }
    }
}
