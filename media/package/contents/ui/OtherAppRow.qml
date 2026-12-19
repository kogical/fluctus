// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// An app playing sound that is not a media source (a game, a call): its icon, name and volume.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

RowLayout {
    id: other

    property var app: null
    property color textColor: Kirigami.Theme.textColor

    spacing: Kirigami.Units.largeSpacing

    Kirigami.Icon {
        Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
        Layout.preferredHeight: Layout.preferredWidth
        source: other.app ? other.app.iconName : ""
        fallback: "audio-volume-high"
    }
    QQC2.Label {
        Layout.preferredWidth: Kirigami.Units.gridUnit * 6
        text: other.app ? other.app.name : ""
        color: other.textColor
        elide: Text.ElideRight
        textFormat: Text.PlainText
    }
    VolumeControl {
        Layout.fillWidth: true
        app: other.app
        textColor: other.textColor
    }
}
