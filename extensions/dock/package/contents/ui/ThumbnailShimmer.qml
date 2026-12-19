// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import org.kde.kirigami as Kirigami

// Clean static placeholder shown over PipeWire window preview slots until a live
// frame arrives (e.g. minimized windows on Wayland or right after a plasmashell restart).
Item {
    id: placeholderRoot

    property bool active: true
    property var iconSource
    property real durationFactor: 1.0

    visible: opacity > 0.001
    opacity: active ? 1.0 : 0.0
    clip: true

    Behavior on opacity {
        enabled: placeholderRoot.durationFactor > 0.0
        NumberAnimation {
            duration: Math.round(160 * placeholderRoot.durationFactor)
            easing.type: Easing.OutCubic
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.05)
    }

    Kirigami.Icon {
        anchors.centerIn: parent
        width: Kirigami.Units.iconSizes.large
        height: width
        source: placeholderRoot.iconSource
        opacity: 0.72
    }
}
