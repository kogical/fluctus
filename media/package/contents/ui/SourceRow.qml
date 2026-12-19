// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// One source in the list, built from the user's row blocks: cover, app badge, title, artist (or
// the app's name), volume, previous, play/pause and next. Tapping a row pins its source
// as the best one; double-tapping brings the app forward.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

import "Style.js" as Style

Item {
    id: row

    required property var model
    property var sources: null
    property var blocks: []
    property color accent: Kirigami.Theme.highlightColor
    property color textColor: Kirigami.Theme.textColor
    property int look: 0

    property var player: model.player
    readonly property bool pinned: sources && sources.pinnedKey === model.key
    readonly property real artSize: height - Kirigami.Units.smallSpacing * 2

    function has(id) {
        for (let i = 0; i < blocks.length; ++i) {
            if (blocks[i].id === id) {
                return blocks[i].visible;
            }
        }
        return false;
    }

    Rectangle {
        anchors.fill: parent
        radius: row.look === 2 ? Kirigami.Units.cornerRadius : Math.min(height / 3, Kirigami.Units.gridUnit)
        color: Style.alpha(row.model.best ? row.accent : row.textColor,
            row.model.best ? 0.16 : (hover.hovered ? 0.08 : (row.look === 2 ? 0 : 0.04)))
        border.width: row.pinned ? 1 : 0
        border.color: Style.alpha(row.accent, 0.6)
    }

    HoverHandler {
        id: hover
    }
    TapHandler {
        onTapped: {
            if (row.sources) {
                row.sources.togglePin(row.player);
            }
        }
        onDoubleTapped: {
            if (row.player && row.player.canRaise) {
                row.player.raise();
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Kirigami.Units.smallSpacing
        anchors.rightMargin: Kirigami.Units.smallSpacing
        spacing: Kirigami.Units.largeSpacing

        // Blocks keep the user's order: each one is placed by its index in the list.
        Repeater {
            model: row.blocks.filter(b => b.visible && b.id !== "badge")
            delegate: Loader {
                required property var modelData
                Layout.fillWidth: modelData.id === "title"
                Layout.fillHeight: true
                sourceComponent: {
                    switch (modelData.id) {
                    case "cover": return coverComponent;
                    case "title": return textComponent;
                    case "subtitle": return row.has("title") ? null : textComponent;
                    case "volume": return volumeComponent;
                    case "playpause": return playComponent;
                    case "prev": return prevComponent;
                    case "next": return nextComponent;
                    default: return null;
                    }
                }
            }
        }
    }

    Component {
        id: coverComponent
        Item {
            implicitWidth: row.artSize
            CoverArt {
                anchors.centerIn: parent
                width: row.artSize
                height: row.artSize
                source: row.player ? row.player.artUrl : ""
                fallbackIcon: row.model.iconName
                accent: row.accent
                textColor: row.textColor
                look: row.look
            }
            // The app's icon on the cover's corner.
            Kirigami.Icon {
                visible: row.has("badge")
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: -2
                width: Math.round(row.artSize * 0.42)
                height: width
                source: row.model.iconName
                fallback: "applications-multimedia"
            }
        }
    }

    // Title over subtitle, as one block, wherever "title" (or "subtitle" alone) sits.
    Component {
        id: textComponent
        RowLayout {
            spacing: Kirigami.Units.smallSpacing
            Kirigami.Icon {
                visible: row.has("badge") && !row.has("cover")
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Layout.preferredWidth
                source: row.model.iconName
                fallback: "applications-multimedia"
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                spacing: 0
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: row.has("title")
                    text: row.player && row.player.track.length > 0 ? row.player.track : row.model.name
                    color: row.textColor
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    visible: row.has("subtitle")
                    // Never repeat the title: the artist, else the app (when the title is the track), else the state.
                    text: {
                        if (!row.player) {
                            return "";
                        }
                        if (row.player.artist.length > 0) {
                            return row.player.artist;
                        }
                        if (row.player.track.length > 0) {
                            return row.has("title") ? row.model.name : row.player.track;
                        }
                        return row.player.playing ? i18n("Playing") : i18n("Paused");
                    }
                    color: row.textColor
                    opacity: 0.65
                    font: Kirigami.Theme.smallFont
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
            }
        }
    }

    Component {
        id: volumeComponent
        VolumeControl {
            player: row.player
            textColor: row.textColor
            compact: true
        }
    }

    Component {
        id: playComponent
        Item {
            implicitWidth: playButton.implicitWidth
            TransportControls {
                id: playButton
                anchors.centerIn: parent
                player: row.player
                sources: row.sources
                accent: row.accent
                textColor: row.textColor
                look: row.look === 2 ? 2 : 0
                showSkip: false
                buttonSize: Math.round(Kirigami.Units.iconSizes.smallMedium * 1.1)
            }
        }
    }

    // Skip buttons stay put whether or not the player can skip, so rows line up; they fade when
    // it can't (a browser tab, a stream).
    component SkipButton: QQC2.ToolButton {
        id: skip
        property bool available: false
        icon.color: row.textColor
        display: QQC2.AbstractButton.IconOnly
        enabled: available
        opacity: available ? 1 : 0.3
        QQC2.ToolTip.text: text
        QQC2.ToolTip.visible: hovered
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }

    Component {
        id: prevComponent
        SkipButton {
            icon.name: "media-skip-backward"
            text: i18n("Previous")
            available: row.player !== null && row.player.canGoPrevious
            onClicked: row.player.previous()
        }
    }

    Component {
        id: nextComponent
        SkipButton {
            icon.name: "media-skip-forward"
            text: i18n("Next")
            available: row.player !== null && row.player.canGoNext
            onClicked: row.player.next()
        }
    }
}
