// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Layout page: which parts the card, a list row and the panel strip show, and in what order.
// A list on the left picks the part list to edit (the same sidebar as Fluctus Dock's Stacks
// page), the editor on the right shows and reorders its blocks.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM

KCM.AbstractKCM {
    id: page

    property string cfg_cardBlocks
    property string cfg_rowBlocks
    property string cfg_stripBlocks

    property int selected: 0

    readonly property var lists: [
        { name: i18n("Card"), icon: "view-media-artist", hint: i18n("The card shows one source. When the widget is too small for everything, the album, source app, times, volume, artist and chips give way first, in that order.") },
        { name: i18n("List Row"), icon: "view-list-details", hint: i18n("Each source in the list is one row.") },
        { name: i18n("Panel Strip"), icon: "view-split-left-right", hint: i18n("What the widget shows in a panel. Vertical and very short panels show the cover alone.") }
    ]

    readonly property var metadata: [
        {
            cover: { title: i18n("Cover"), description: i18n("The album art, or the app's icon"), icon: "media-album-cover" },
            title: { title: i18n("Title"), description: "", icon: "view-media-title" },
            artist: { title: i18n("Artist"), description: "", icon: "view-media-artist" },
            album: { title: i18n("Album"), description: "", icon: "media-optical-audio" },
            scrubber: { title: i18n("Progress bar"), description: i18n("Drag or click to jump"), icon: "media-seek-forward" },
            times: { title: i18n("Times"), description: i18n("Elapsed and remaining"), icon: "chronometer" },
            controls: { title: i18n("Controls"), description: i18n("Previous, play/pause, next"), icon: "media-playback-start" },
            volume: { title: i18n("Volume"), description: i18n("This app's volume"), icon: "audio-volume-high" },
            source: { title: i18n("Source app"), description: i18n("Click to bring the app forward"), icon: "applications-multimedia" },
            chips: { title: i18n("Other sources"), description: i18n("Paused sources, one click away"), icon: "view-list-icons" }
        },
        {
            cover: { title: i18n("Cover"), description: "", icon: "media-album-cover" },
            badge: { title: i18n("App badge"), description: i18n("The app's icon on the cover"), icon: "applications-multimedia" },
            title: { title: i18n("Title"), description: "", icon: "view-media-title" },
            subtitle: { title: i18n("Artist or app"), description: "", icon: "view-media-artist" },
            volume: { title: i18n("Volume"), description: "", icon: "audio-volume-high" },
            playpause: { title: i18n("Play/pause"), description: "", icon: "media-playback-start" },
            next: { title: i18n("Next"), description: i18n("Shown on hover"), icon: "media-skip-forward" }
        },
        {
            cover: { title: i18n("Cover"), description: "", icon: "media-album-cover" },
            title: { title: i18n("Title"), description: "", icon: "view-media-title" },
            artist: { title: i18n("Artist"), description: "", icon: "view-media-artist" },
            prev: { title: i18n("Previous"), description: "", icon: "media-skip-backward" },
            playpause: { title: i18n("Play/pause"), description: "", icon: "media-playback-start" },
            next: { title: i18n("Next"), description: "", icon: "media-skip-forward" }
        }
    ]

    function specFor(index) {
        return index === 1 ? cfg_rowBlocks : (index === 2 ? cfg_stripBlocks : cfg_cardBlocks);
    }

    function setSpec(index, spec) {
        if (index === 1) {
            cfg_rowBlocks = spec;
        } else if (index === 2) {
            cfg_stripBlocks = spec;
        } else {
            cfg_cardBlocks = spec;
        }
    }

    topPadding: 0
    bottomPadding: 0
    leftPadding: 0
    rightPadding: 0

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---- The lists ----
        QQC2.ScrollView {
            Layout.fillHeight: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 9
            Kirigami.Theme.colorSet: Kirigami.Theme.View
            Kirigami.Theme.inherit: false
            background: Rectangle {
                color: Kirigami.Theme.backgroundColor
            }

            ListView {
                model: page.lists
                clip: true
                delegate: QQC2.ItemDelegate {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    highlighted: page.selected === index
                    onClicked: page.selected = index
                    contentItem: RowLayout {
                        spacing: Kirigami.Units.smallSpacing
                        Kirigami.Icon {
                            source: modelData.icon
                            Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                            Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: modelData.name
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }

        Kirigami.Separator {
            Layout.fillHeight: true
        }

        // ---- The editor ----
        QQC2.ScrollView {
            id: detailScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth

            ColumnLayout {
                width: detailScroll.availableWidth
                spacing: Kirigami.Units.largeSpacing

                Kirigami.Heading {
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.largeSpacing
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    level: 3
                    text: page.lists[page.selected].name
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    text: page.lists[page.selected].hint + " " + i18n("Tick a part to show it, drag it or use the arrows to move it.")
                    wrapMode: Text.WordWrap
                    opacity: 0.78
                }

                BlockEditor {
                    Layout.fillWidth: true
                    Layout.margins: Kirigami.Units.largeSpacing
                    blockSet: page.selected
                    metadata: page.metadata[page.selected]
                    spec: page.specFor(page.selected)
                    onEdited: next => page.setSpec(page.selected, next)
                }
            }
        }
    }
}
