// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// The content of a stack's hover tooltip: its name and a short app count. Display only: no mouse
// handling of any kind, so nothing here can click, launch or activate anything.
Item {
    id: tip

    property string title: ""
    property string subtitle: ""

    implicitWidth: column.implicitWidth + Kirigami.Units.largeSpacing * 2
    implicitHeight: column.implicitHeight + Kirigami.Units.largeSpacing * 2

    ColumnLayout {
        id: column
        anchors.centerIn: parent
        spacing: Kirigami.Units.smallSpacing / 2

        Text {
            Layout.alignment: Qt.AlignHCenter
            text: tip.title
            textFormat: Text.PlainText
            font.bold: true
            color: Kirigami.Theme.textColor
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            visible: tip.subtitle.length > 0
            text: tip.subtitle
            textFormat: Text.PlainText
            font: Kirigami.Theme.smallFont
            color: Kirigami.Theme.textColor
            opacity: 0.7
        }
    }
}
