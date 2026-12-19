// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Every source as a row, best first; two columns once the widget is wide enough. With "Other
// apps making sound" on, apps that play audio without being a media source follow as
// volume-only rows. Rows glide to their new place when the order changes.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid

Item {
    id: list

    property var sources: null
    property color accent: Kirigami.Theme.highlightColor
    property color textColor: Kirigami.Theme.textColor
    property int look: 0

    readonly property var cfg: Plasmoid.configuration
    readonly property var rowBlocks: Plasmoid.blocks(cfg.rowBlocks, 1)
    readonly property int columns: width >= Kirigami.Units.gridUnit * 26 ? 2 : 1
    readonly property real rowHeight: Math.round(Kirigami.Units.gridUnit * 2.9)
    readonly property var others: cfg.showOtherApps ? Plasmoid.audio.others : []
    readonly property real contentHeight: grid.contentHeight + (othersColumn.visible ? othersColumn.implicitHeight + Kirigami.Units.largeSpacing : 0)

    QQC2.ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff

        ColumnLayout {
            width: parent.width
            spacing: Kirigami.Units.largeSpacing

            GridView {
                id: grid
                Layout.fillWidth: true
                Layout.preferredHeight: contentHeight
                interactive: false
                cellWidth: Math.floor(width / list.columns)
                cellHeight: list.rowHeight + Kirigami.Units.smallSpacing
                model: list.sources

                move: Transition {
                    NumberAnimation {
                        properties: "x,y"
                        duration: Kirigami.Units.longDuration
                        easing.type: Easing.OutCubic
                    }
                }
                displaced: Transition {
                    NumberAnimation {
                        properties: "x,y"
                        duration: Kirigami.Units.longDuration
                        easing.type: Easing.OutCubic
                    }
                }
                add: Transition {
                    NumberAnimation {
                        property: "opacity"
                        from: 0
                        to: 1
                        duration: Kirigami.Units.longDuration
                    }
                }

                delegate: SourceRow {
                    width: grid.cellWidth - (list.columns > 1 ? Kirigami.Units.smallSpacing : 0)
                    height: list.rowHeight
                    sources: list.sources
                    blocks: list.rowBlocks
                    accent: list.accent
                    textColor: list.textColor
                    look: list.look
                }
            }

            ColumnLayout {
                id: othersColumn
                Layout.fillWidth: true
                visible: list.others.length > 0
                spacing: Kirigami.Units.smallSpacing

                QQC2.Label {
                    text: i18n("Other apps making sound")
                    color: list.textColor
                    opacity: 0.6
                    font: Kirigami.Theme.smallFont
                }
                Repeater {
                    model: list.others
                    OtherAppRow {
                        required property var modelData
                        Layout.fillWidth: true
                        app: modelData
                        textColor: list.textColor
                    }
                }
            }
        }
    }
}
