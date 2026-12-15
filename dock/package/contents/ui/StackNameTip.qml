// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PlasmaComponents3

// The content of a stack's hover tooltip: its name and a short app count. Display only: no mouse
// handling of any kind, so nothing here can click, launch or activate anything.
Item {
    id: tip

    property string title: ""
    property string subtitle: ""

    // Same padding as ToolTipDelegate's contentPadding (set by the dialog from its glass mode).
    property bool liquidGlass: false
    readonly property int contentPadding: liquidGlass
        ? (Kirigami.Units.largeSpacing + Kirigami.Units.mediumSpacing)
        : Kirigami.Units.largeSpacing

    implicitWidth: column.implicitWidth + contentPadding * 2
    implicitHeight: column.implicitHeight + contentPadding * 2

    ColumnLayout {
        id: column
        anchors.centerIn: parent
        spacing: 0

        // The same label type, font and weight as the regular tooltip's title.
        PlasmaComponents3.Label {
            Layout.alignment: Qt.AlignHCenter
            text: tip.title
            textFormat: Text.PlainText
            font.bold: true
            elide: Text.ElideRight
            maximumLineCount: 1
        }
        PlasmaComponents3.Label {
            Layout.alignment: Qt.AlignHCenter
            visible: tip.subtitle.length > 0
            text: tip.subtitle
            textFormat: Text.PlainText
            opacity: 0.72
            font.pointSize: Kirigami.Theme.smallFont.pointSize
            elide: Text.ElideRight
            maximumLineCount: 1
        }
    }
}
