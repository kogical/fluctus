// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// One text block of the card, by id. Every block is a single line (or a fixed-height row), so
// its height never depends on the card's width and the card can measure blocks before it
// decides on a layout.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

import "Style.js" as Style

Loader {
    id: block

    required property string blockId
    property var player: null
    property var sources: null
    property var chipModel: sources
    property color accent: Kirigami.Theme.highlightColor
    property color textColor: Kirigami.Theme.textColor
    property int look: 0
    /// Type scale: 1 = a mid-sized card.
    property real typeScale: 1
    property bool centered: false

    readonly property real baseSize: Kirigami.Theme.defaultFont.pixelSize > 0
        ? Kirigami.Theme.defaultFont.pixelSize
        : Math.round(Kirigami.Units.gridUnit * 0.75)
    readonly property int textAlign: centered ? Text.AlignHCenter : Text.AlignLeft

    Layout.fillWidth: true

    sourceComponent: {
        switch (blockId) {
        case "title": return titleComponent;
        case "artist": return artistComponent;
        case "album": return albumComponent;
        case "scrubber": return scrubberComponent;
        case "times": return timesComponent;
        case "controls": return controlsComponent;
        case "volume": return volumeComponent;
        case "source": return sourceComponent_;
        case "chips": return chipsComponent;
        default: return null;
        }
    }

    Component {
        id: titleComponent
        QQC2.Label {
            text: block.player ? (block.player.track.length > 0 ? block.player.track : block.player.identity) : ""
            color: block.textColor
            font.pixelSize: Math.round(block.baseSize * 1.3 * block.typeScale)
            font.weight: block.look === 2 ? Font.Medium : Font.DemiBold
            elide: Text.ElideRight
            maximumLineCount: 1
            horizontalAlignment: block.textAlign
            textFormat: Text.PlainText
        }
    }

    Component {
        id: artistComponent
        QQC2.Label {
            text: block.player ? block.player.artist : ""
            color: block.textColor
            opacity: 0.78
            font.pixelSize: Math.round(block.baseSize * 1.05 * block.typeScale)
            elide: Text.ElideRight
            maximumLineCount: 1
            horizontalAlignment: block.textAlign
            textFormat: Text.PlainText
        }
    }

    Component {
        id: albumComponent
        QQC2.Label {
            text: block.player ? block.player.album : ""
            color: block.textColor
            opacity: 0.55
            font.pixelSize: Math.round(block.baseSize * 0.92 * block.typeScale)
            elide: Text.ElideRight
            maximumLineCount: 1
            horizontalAlignment: block.textAlign
            textFormat: Text.PlainText
        }
    }

    Component {
        id: scrubberComponent
        Scrubber {
            player: block.player
            accent: block.accent
            textColor: block.textColor
            thickness: Math.max(3, Math.round(4 * block.typeScale))
        }
    }

    Component {
        id: timesComponent
        RowLayout {
            id: times
            property real position: 0
            function refresh() {
                position = block.player ? block.player.currentPosition() : 0;
            }
            Timer {
                interval: 1000
                repeat: true
                running: block.visible && block.player !== null && block.player.playing
                triggeredOnStart: true
                onTriggered: times.refresh()
            }
            Connections {
                target: block.player
                function onPositionChanged() { times.refresh(); }
                function onMetadataChanged() { times.refresh(); }
            }
            Component.onCompleted: refresh()

            QQC2.Label {
                text: Style.formatTime(times.position)
                color: block.textColor
                opacity: 0.6
                font.pixelSize: Math.round(block.baseSize * 0.82 * block.typeScale)
                font.features: { "tnum": 1 }
            }
            Item {
                Layout.fillWidth: true
            }
            QQC2.Label {
                text: block.player && block.player.length > 0
                    ? "−" + Style.formatTime(Math.max(0, block.player.length - times.position))
                    : ""
                color: block.textColor
                opacity: 0.6
                font.pixelSize: Math.round(block.baseSize * 0.82 * block.typeScale)
                font.features: { "tnum": 1 }
            }
        }
    }

    Component {
        id: controlsComponent
        Item {
            implicitHeight: controls.implicitHeight
            TransportControls {
                id: controls
                anchors.horizontalCenter: parent.horizontalCenter
                player: block.player
                sources: block.sources
                accent: block.accent
                textColor: block.textColor
                look: block.look
                buttonSize: Math.round(Kirigami.Units.iconSizes.medium * block.typeScale)
            }
        }
    }

    Component {
        id: volumeComponent
        VolumeControl {
            player: block.player
            textColor: block.textColor
        }
    }

    Component {
        id: sourceComponent_
        RowLayout {
            spacing: Kirigami.Units.smallSpacing
            Kirigami.Icon {
                Layout.preferredWidth: Math.round(Kirigami.Units.iconSizes.small * block.typeScale)
                Layout.preferredHeight: Layout.preferredWidth
                source: block.sources && block.player ? block.sources.iconFor(block.player) : ""
                fallback: "applications-multimedia"
            }
            QQC2.Label {
                Layout.fillWidth: !block.centered
                text: block.player ? block.player.identity : ""
                color: block.textColor
                opacity: 0.6
                font.pixelSize: Math.round(block.baseSize * 0.85 * block.typeScale)
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            HoverHandler {
                cursorShape: block.player && block.player.canRaise ? Qt.PointingHandCursor : Qt.ArrowCursor
            }
            TapHandler {
                enabled: block.player !== null && block.player.canRaise
                onTapped: block.player.raise()
            }
        }
    }

    // The other sources, one tap away: tapping one pins it as the card's source.
    Component {
        id: chipsComponent
        ListView {
            id: chips
            implicitHeight: count > 1 ? Math.round(Kirigami.Units.gridUnit * 1.4 * block.typeScale) : 0
            orientation: ListView.Horizontal
            spacing: Kirigami.Units.smallSpacing
            clip: true
            interactive: contentWidth > width
            boundsBehavior: Flickable.StopAtBounds
            model: block.chipModel

            delegate: Item {
                id: chip
                required property var model
                readonly property bool isBest: model.best
                width: isBest ? 0 : chipRow.implicitWidth + Kirigami.Units.largeSpacing * 1.5
                height: ListView.view.height
                visible: !isBest

                Rectangle {
                    anchors.fill: parent
                    radius: height / 2
                    color: Style.alpha(block.textColor, chipMouse.containsMouse ? 0.16 : 0.09)
                }
                RowLayout {
                    id: chipRow
                    anchors.centerIn: parent
                    spacing: Kirigami.Units.smallSpacing
                    Kirigami.Icon {
                        Layout.preferredWidth: Math.round(chip.height * 0.6)
                        Layout.preferredHeight: Layout.preferredWidth
                        source: chip.model.iconName
                        fallback: "applications-multimedia"
                    }
                    QQC2.Label {
                        text: chip.model.name
                        color: block.textColor
                        font.pixelSize: Math.round(block.baseSize * 0.82 * block.typeScale)
                        textFormat: Text.PlainText
                    }
                    Kirigami.Icon {
                        visible: chip.model.playing
                        Layout.preferredWidth: Math.round(chip.height * 0.45)
                        Layout.preferredHeight: Layout.preferredWidth
                        source: "media-playback-playing"
                        isMask: true
                        color: block.accent
                    }
                }
                MouseArea {
                    id: chipMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (block.sources) {
                            block.sources.togglePin(chip.model.player);
                        }
                    }
                }
            }
        }
    }
}
