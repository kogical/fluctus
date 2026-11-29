// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later
//
// KWin declarative script for bench.py: stretches the "fluctusbench-video" window over the whole
// output, including the area reserved by panels, so the test pattern animates behind the dock.
// (Maximizing stops at the dock's strut, which only puts the video next to the glass.)
import QtQuick
import org.kde.kwin

Item {
    Timer {
        interval: 500
        repeat: true
        running: true
        onTriggered: {
            const windows = Workspace.windows;
            for (let i = 0; i < windows.length; ++i) {
                const w = windows[i];
                if (w.caption.indexOf("fluctusbench-video") < 0) {
                    continue;
                }
                const area = Workspace.clientArea(KWin.FullScreenArea, w);
                const g = w.frameGeometry;
                if (g.x !== area.x || g.y !== area.y || g.width !== area.width || g.height !== area.height) {
                    w.noBorder = true;
                    w.frameGeometry = area;
                }
            }
        }
    }
}
