// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Layout page: what the widget shows and how it is arranged. A slim header holds the one choice
// that affects everything (card, list or both by turns) and tabs for the card, the list and the
// panel. Each tab scrolls: a live preview, the tab's own options, then its parts, which can be
// shown, hidden and reordered.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

KCM.SimpleKCM {
    id: page

    property string cfg_activePreset
    property alias cfg_mode: modeCombo.currentIndex
    property int cfg_cardLayout
    property bool cfg_showOtherApps
    property int cfg_panelWheel
    property int cfg_panelEmpty
    property string cfg_cardBlocks
    property string cfg_rowBlocks
    property string cfg_stripBlocks

    property int selected: 0
    readonly property bool liquidAvailable: Plasmoid.glassEffectState === 2

    // Editing what a preset sets means the widget no longer matches it.
    function markCustom() {
        cfg_activePreset = "";
    }

    readonly property var metadata: [
        {
            cover: { title: i18n("Cover"), description: i18n("The album art, or the app's icon"), icon: "media-album-cover" },
            title: { title: i18n("Title"), description: "", icon: "view-media-title" },
            artist: { title: i18n("Artist"), description: "", icon: "view-media-artist" },
            album: { title: i18n("Album"), description: "", icon: "media-optical-audio" },
            scrubber: { title: i18n("Progress bar"), description: i18n("Drag or click to jump"), icon: "media-seek-forward" },
            times: { title: i18n("Times"), description: i18n("Elapsed and remaining"), icon: "chronometer" },
            controls: { title: i18n("Controls"), description: i18n("Previous, play/pause, next"), icon: "media-playback-start" },
            volume: { title: i18n("Volume"), description: i18n("This app's own volume"), icon: "audio-volume-high" },
            source: { title: i18n("Source app"), description: i18n("Click to bring the app forward"), icon: "applications-multimedia" },
            chips: { title: i18n("Other sources"), description: i18n("Paused sources, one click away"), icon: "view-list-icons" }
        },
        {
            cover: { title: i18n("Cover"), description: "", icon: "media-album-cover" },
            badge: { title: i18n("App badge"), description: i18n("The app's icon on the cover"), icon: "applications-multimedia" },
            title: { title: i18n("Title"), description: "", icon: "view-media-title" },
            subtitle: { title: i18n("Artist or app"), description: "", icon: "view-media-artist" },
            volume: { title: i18n("Volume"), description: i18n("This app's own volume"), icon: "audio-volume-high" },
            prev: { title: i18n("Previous"), description: "", icon: "media-skip-backward" },
            playpause: { title: i18n("Play/pause"), description: "", icon: "media-playback-start" },
            next: { title: i18n("Next"), description: "", icon: "media-skip-forward" }
        },
        {
            cover: { title: i18n("Cover"), description: i18n("Vertical panels show only this"), icon: "media-album-cover" },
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
            markCustom();
        } else if (index === 2) {
            cfg_stripBlocks = spec;
        } else {
            cfg_cardBlocks = spec;
            markCustom();
        }
    }

    header: ColumnLayout {
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.smallSpacing

            QQC2.Label {
                text: i18n("Show:")
            }
            QQC2.ComboBox {
                id: modeCombo
                model: [i18n("A card, or a list once two play"), i18n("Always a card"), i18n("Always a list")]
                onActivated: page.markCustom()
            }
            Item {
                Layout.fillWidth: true
            }
        }

        QQC2.TabBar {
            id: tabs
            Layout.fillWidth: true
            currentIndex: page.selected
            onCurrentIndexChanged: page.selected = currentIndex

            QQC2.TabButton {
                text: i18n("Card")
                icon.name: "view-media-artist"
            }
            QQC2.TabButton {
                text: i18n("List")
                icon.name: "view-list-details"
            }
            QQC2.TabButton {
                text: i18n("Panel")
                icon.name: "view-split-left-right"
            }
        }
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        // The panel opens the card, so the Panel tab has no preview of its own.
        MediaPreview {
            visible: page.selected !== 2
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 10
            kind: page.selected === 1 ? "list" : "card"
            look: Plasmoid.configuration.look
            coverTint: Plasmoid.configuration.coverTint
            material: Plasmoid.configuration.surfaceMaterial
            cornerRadius: Plasmoid.configuration.cornerRadius
            cardBlocks: page.cfg_cardBlocks
            cardLayout: page.cfg_cardLayout
            rowBlocks: page.cfg_rowBlocks
            liquidAvailable: page.liquidAvailable
        }

        Kirigami.FormLayout {
            Layout.fillWidth: true

            // Card
            QQC2.ComboBox {
                id: coverCombo
                visible: page.selected === 0
                Kirigami.FormData.label: i18n("Cover:")
                model: [i18n("Wherever it fits best"), i18n("Above the text"), i18n("Left of the text")]
                currentIndex: page.cfg_cardLayout
                onActivated: {
                    page.cfg_cardLayout = currentIndex;
                    page.markCustom();
                }
            }
            ConfigHint {
                visible: page.selected === 0 && coverCombo.currentIndex === 0
                text: i18n("Above on tall widgets, on the left on wide ones, a slim bar when very wide and short.")
            }

            // List
            QQC2.CheckBox {
                visible: page.selected === 1
                Kirigami.FormData.label: i18n("Also list:")
                text: i18n("Other apps making sound")
                checked: page.cfg_showOtherApps
                onToggled: page.cfg_showOtherApps = checked
            }
            ConfigHint {
                visible: page.selected === 1
                text: i18n("Games, calls and other apps that keep playing sound, each with a volume slider.")
            }

            // Panel
            QQC2.ComboBox {
                visible: page.selected === 2
                Kirigami.FormData.label: i18n("Scroll wheel:")
                model: [i18n("Changes the volume"), i18n("Seeks"), i18n("Does nothing")]
                currentIndex: page.cfg_panelWheel
                onActivated: page.cfg_panelWheel = currentIndex
            }
            QQC2.ComboBox {
                visible: page.selected === 2
                Kirigami.FormData.label: i18n("Nothing playing:")
                model: [i18n("Hide the widget"), i18n("Show a placeholder")]
                currentIndex: page.cfg_panelEmpty
                onActivated: page.cfg_panelEmpty = currentIndex
            }
            ConfigHint {
                visible: page.selected === 2
                text: i18n("Middle-click plays or pauses.")
            }

            Kirigami.Separator {
                Kirigami.FormData.isSection: true
                Kirigami.FormData.label: i18n("Parts")
            }
        }

        BlockEditor {
            Layout.fillWidth: true
            Layout.maximumWidth: Kirigami.Units.gridUnit * 30
            Layout.alignment: Qt.AlignHCenter
            blockSet: page.selected
            metadata: page.metadata[page.selected]
            spec: page.specFor(page.selected)
            onEdited: next => page.setSpec(page.selected, next)
        }
    }
}
