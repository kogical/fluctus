// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Short explanatory text placed under a setting (matches Fluctus Dock & Battery).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.Label {
    Layout.fillWidth: true
    Layout.maximumWidth: Kirigami.Units.gridUnit * 22
    Layout.bottomMargin: Kirigami.Units.smallSpacing
    wrapMode: Text.WordWrap
    font: Kirigami.Theme.smallFont
    color: Kirigami.Theme.disabledTextColor
    textFormat: Text.PlainText
}
