// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Layout page: what the widget shows and how it is arranged. The header holds a live preview and
// the one choice that affects everything (card, list or both by turns). Below it, a sidebar picks
// the card, the list or the panel; each has its own options and its parts, which can be shown,
// hidden and reordered (the same sidebar as Fluctus Dock's Stacks page).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

KCM.AbstractKCM {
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

    readonly property var modeDescriptions: [
        i18n("A card while one source is playing, with the others as chips to switch to. A list once two or more play."),
        i18n("Always a card, for the source that started playing last or the one you clicked."),
        i18n("Always a list of every source.")
    ]

    readonly property var sections: [
        { name: i18n("Card"), icon: "view-media-artist" },
        { name: i18n("List"), icon: "view-list-details" },
        { name: i18n("Panel"), icon: "view-split-left-right" }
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

    topPadding: 0
    bottomPadding: 0
    leftPadding: 0
    rightPadding: 0

    header: ColumnLayout {
        spacing: 0

        MediaPreview {
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 10
            // The Panel section previews the card the panel opens.
            kind: page.selected === 1 ? "list" : "card"
            look: Plasmoid.configuration.look
            coverTint: Plasmoid.configuration.coverTint
            material: Plasmoid.configuration.surfaceMaterial
            cornerRadius: Plasmoid.configuration.cornerRadius
            cardBlocks: page.cfg_cardBlocks
            cardLayout: page.cfg_cardLayout
            rowBlocks: page.cfg_rowBlocks
            wallpaper: lightWallpaperSwitch.checked ? 1 : 0
            liquidAvailable: page.liquidAvailable
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.largeSpacing
            Layout.rightMargin: Kirigami.Units.largeSpacing
            Layout.topMargin: Kirigami.Units.smallSpacing
            Layout.bottomMargin: Kirigami.Units.smallSpacing

            QQC2.Label {
                Layout.fillWidth: true
                text: i18n("Preview with sample tracks on a sample wallpaper.")
                font: Kirigami.Theme.smallFont
                color: Kirigami.Theme.disabledTextColor
                elide: Text.ElideRight
            }
            QQC2.Switch {
                id: lightWallpaperSwitch
                text: i18n("Light wallpaper")
            }
        }

        Kirigami.Separator {
            Layout.fillWidth: true
        }

        Kirigami.FormLayout {
            Layout.fillWidth: true
            Layout.topMargin: Kirigami.Units.smallSpacing
            Layout.bottomMargin: Kirigami.Units.smallSpacing

            QQC2.ComboBox {
                id: modeCombo
                Kirigami.FormData.label: i18n("Show:")
                model: [i18n("A card or a list, as needed"), i18n("Always a card"), i18n("Always a list")]
                onActivated: page.markCustom()
            }

            ConfigHint {
                text: page.modeDescriptions[Math.max(0, modeCombo.currentIndex)]
            }
        }

        Kirigami.Separator {
            Layout.fillWidth: true
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---- Card, List, Panel ----
        QQC2.ScrollView {
            Layout.fillHeight: true
            Layout.preferredWidth: Kirigami.Units.gridUnit * 8
            Kirigami.Theme.colorSet: Kirigami.Theme.View
            Kirigami.Theme.inherit: false
            background: Rectangle {
                color: Kirigami.Theme.backgroundColor
            }

            ListView {
                model: page.sections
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

        // ---- The section's options and parts ----
        QQC2.ScrollView {
            id: detailScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth

            ColumnLayout {
                width: detailScroll.availableWidth
                spacing: Kirigami.Units.largeSpacing

                Kirigami.FormLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.largeSpacing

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
                        visible: page.selected === 0
                        text: [
                            i18n("Above on tall widgets, on the left on wide ones; a slim bar when very wide and short, just the controls when small."),
                            i18n("The cover above everything else, whatever the widget's shape."),
                            i18n("The cover on the left, everything else on the right.")
                        ][Math.max(0, coverCombo.currentIndex)]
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
                        text: i18n("Games, calls and anything else that plays sound without being a media player, each with a volume slider.")
                    }

                    // Panel
                    QQC2.ComboBox {
                        id: wheelCombo
                        visible: page.selected === 2
                        Kirigami.FormData.label: i18n("Scroll wheel:")
                        model: [i18n("Changes the volume"), i18n("Seeks"), i18n("Does nothing")]
                        currentIndex: page.cfg_panelWheel
                        onActivated: page.cfg_panelWheel = currentIndex
                    }
                    QQC2.ComboBox {
                        id: emptyCombo
                        visible: page.selected === 2
                        Kirigami.FormData.label: i18n("Nothing playing:")
                        model: [i18n("Hide the widget"), i18n("Show a placeholder")]
                        currentIndex: page.cfg_panelEmpty
                        onActivated: page.cfg_panelEmpty = currentIndex
                    }
                    ConfigHint {
                        visible: page.selected === 2
                        text: i18n("Click opens the card or list, middle-click plays or pauses. In Edit Mode the widget always shows, so you can still find it.")
                    }
                }

                Kirigami.Separator {
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    text: [
                        i18n("Parts of the card. When the widget is too small for all of them, the other sources, album, source app, times, volume and artist give way first, in that order."),
                        i18n("Parts of each row in the list."),
                        i18n("Parts of the widget in a panel.")
                    ][page.selected] + " " + i18n("Tick a part to show it; drag it or use the arrows to move it.")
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
