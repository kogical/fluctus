// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Two identical windows of one process, like the same dock on two monitors. Each must get its own
// glass: `just glass nested` should report shapes=1 for both, never shapes=2 for one of them.
//   DEMO_QML=libs/glassclient/examples/TwinPills.qml just glass nested
import QtQuick
import QtQuick.Window
import Kogical.FluctusGlass

Window {
    id: first
    width: 600
    height: 120
    visible: true
    title: "Twin pill"
    color: "transparent"
    flags: Qt.FramelessWindowHint

    GlassArea {
        anchors.fill: parent
        anchors.margins: 20
        radius: 18
    }

    Window {
        width: first.width
        height: first.height
        visible: true
        title: first.title
        color: "transparent"
        flags: Qt.FramelessWindowHint

        GlassArea {
            anchors.fill: parent
            anchors.margins: 20
            radius: 18
        }
    }
}
