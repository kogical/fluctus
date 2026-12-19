// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Nothing playing: the widget keeps its size and shows a placeholder cover and "Nothing playing"
// in the same place a card would, cover above on tall widgets and to the left on wide ones.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

import "Style.js" as Style

Item {
    id: empty

    property color textColor: Kirigami.Theme.textColor
    property int look: 0

    readonly property bool side: width > height * 1.25
    readonly property real coverSize: Math.max(0, side
        ? Math.min(height, width * 0.42)
        : Math.min(width, height - text.implicitHeight - Kirigami.Units.largeSpacing))

    CoverArt {
        id: cover
        visible: empty.coverSize >= Kirigami.Units.gridUnit * 2.5
        width: empty.coverSize
        height: empty.coverSize
        x: empty.side ? 0 : Math.round((empty.width - width) / 2)
        y: empty.side ? Math.round((empty.height - height) / 2)
            : Math.round((empty.height - height - text.implicitHeight - Kirigami.Units.largeSpacing) / 2)
        fallbackIcon: "media-album-cover"
        accent: empty.textColor
        textColor: empty.textColor
        look: empty.look
    }

    ColumnLayout {
        id: text
        spacing: 0
        x: empty.side && cover.visible ? empty.coverSize + Kirigami.Units.largeSpacing * 1.5 : 0
        width: empty.width - x
        y: empty.side || !cover.visible
            ? Math.round((empty.height - implicitHeight) / 2)
            : cover.y + empty.coverSize + Kirigami.Units.largeSpacing

        QQC2.Label {
            Layout.fillWidth: true
            text: i18n("Nothing playing")
            color: empty.textColor
            font.pixelSize: Math.round(Kirigami.Units.gridUnit * 0.9)
            font.weight: Font.DemiBold
            horizontalAlignment: empty.side || !cover.visible ? Text.AlignLeft : Text.AlignHCenter
            elide: Text.ElideRight
        }
        QQC2.Label {
            Layout.fillWidth: true
            text: i18n("Play something in any media app")
            color: Style.alpha(empty.textColor, 0.6)
            font: Kirigami.Theme.smallFont
            horizontalAlignment: empty.side || !cover.visible ? Text.AlignLeft : Text.AlignHCenter
            elide: Text.ElideRight
        }
    }
}
