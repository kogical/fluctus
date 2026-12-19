// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Shared Fluctus settings slider with a fixed-width tabular value read-out.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

RowLayout {
    id: row

    property alias value: slider.value
    property alias from: slider.from
    property alias to: slider.to
    property alias stepSize: slider.stepSize
    property var format: function(v) { return String(Math.round(v)); }

    signal moved()

    spacing: Kirigami.Units.largeSpacing
    Layout.fillWidth: true
    Layout.maximumWidth: Kirigami.Units.gridUnit * 22

    QQC2.Slider {
        id: slider
        Layout.fillWidth: true
        onMoved: row.moved()
    }

    QQC2.Label {
        Layout.minimumWidth: Kirigami.Units.gridUnit * 4.5
        horizontalAlignment: Text.AlignRight
        text: row.format(slider.value)
        font.features: { "tnum": 1 }
    }
}
