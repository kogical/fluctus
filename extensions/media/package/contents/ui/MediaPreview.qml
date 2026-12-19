// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Live preview for the settings pages: the real card or list, with sample tracks (never the
// user's players), on a sample wallpaper, inside the material the user would actually get
// (Liquid Glass only when Fluctus Glass is running, otherwise Frosted).
import QtQuick
import org.kde.kirigami as Kirigami
import org.kde.ksvg as KSvg
import Kogical.LiquidGlass

import "Style.js" as Style

Item {
    id: preview

    /// "card" or "list"
    property string kind: "card"
    property int look: 0
    property bool coverTint: true
    /// 0 = Liquid Glass, 1 = Frosted, 2 = Plasma theme
    property int material: 0
    property real cornerRadius: 22
    property string cardBlocks: ""
    property int cardLayout: 0
    property string rowBlocks: ""
    /// 0 = dusk (dark), 1 = daylight (light)
    property int wallpaper: 0
    property bool liquidAvailable: false
    /// Which sample track the card shows; the Presets page staggers it so cards differ.
    property int sample: 0

    readonly property bool plasmaTheme: material === 2
    readonly property bool showsLiquid: material === 0 && liquidAvailable
    readonly property bool darkGlass: wallpaper === 0
    readonly property int sampleIndex: sample >= 0 && sample < 3 ? sample : 0
    readonly property var player: players[sampleIndex]
    readonly property color glassText: plasmaTheme ? Kirigami.Theme.textColor : (darkGlass ? "#f5f5f7" : "#1d1d1f")
    readonly property bool ambient: look === 1 && kind === "card"
    readonly property color accent: coverTint && kind === "card"
        ? Style.accentFor(player.tint, darkGlass || ambient)
        : Kirigami.Theme.highlightColor
    readonly property color textColor: ambient ? "#ffffff" : glassText

    implicitWidth: 420
    implicitHeight: 200
    clip: true

    // ---- Sample wallpaper ----
    Item {
        id: wall
        anchors.fill: parent

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: preview.wallpaper === 0 ? "#151a2e" : "#a9cdea" }
                GradientStop { position: 0.55; color: preview.wallpaper === 0 ? "#2d2147" : "#ecd8e6" }
                GradientStop { position: 1.0; color: preview.wallpaper === 0 ? "#0f2a33" : "#f7e6c9" }
            }
        }
        Repeater {
            model: 7
            Rectangle {
                required property int index
                readonly property real s: preview.height * (0.45 + (index % 3) * 0.22)
                x: (index * 0.173 % 1.0) * preview.width - s * 0.3
                y: preview.height * ((index * 0.31) % 1.0) - s * 0.3
                width: s
                height: s
                radius: s / 2
                opacity: 0.8
                color: preview.wallpaper === 0
                    ? Qt.hsla((0.55 + index * 0.08) % 1.0, 0.65, 0.5, 1)
                    : Qt.hsla((0.97 + index * 0.1) % 1.0, 0.6, 0.7, 1)
            }
        }
        // A sharp shape so the glass's edge is visible.
        Rectangle {
            x: card.x + card.width * 0.78
            y: card.y - preview.height * 0.15
            width: preview.width * 0.05
            height: preview.height * 0.6
            rotation: 16
            color: preview.wallpaper === 0 ? "#ffb347" : "#ff6f61"
        }
    }

    // ---- The widget ----
    Item {
        id: card
        readonly property real maxH: preview.height - Kirigami.Units.largeSpacing * 2
        width: Math.min(preview.width - Kirigami.Units.largeSpacing * 2,
            preview.kind === "list" ? Kirigami.Units.gridUnit * 30 : maxH * 1.75)
        height: maxH
        anchors.centerIn: parent

        property point lastPointer: Qt.point(width / 2, height / 2)

        HoverHandler {
            id: hover
            blocking: false
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
            onPointChanged: {
                if (hovered) {
                    card.lastPointer = point.position;
                }
            }
        }

        LiquidGlass {
            anchors.fill: parent
            visible: !preview.plasmaTheme
            material: preview.showsLiquid ? "liquid" : "frosted"
            dark: preview.darkGlass
            radius: Math.min(preview.cornerRadius, Math.min(width, height) / 2)
            backdrop: wall
            backdropRevision: Math.round(preview.width) + Math.round(preview.height) * 10000 + preview.wallpaper
            pointer: card.lastPointer
            pointerStrength: preview.showsLiquid && hover.hovered ? 1.0 : 0.0
            Behavior on pointerStrength {
                NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
            }
        }

        KSvg.FrameSvgItem {
            anchors.fill: parent
            visible: preview.plasmaTheme
            imagePath: "widgets/background"
        }

        LookBackdrop {
            anchors.fill: parent
            look: preview.look
            radius: Math.min(preview.cornerRadius, Math.min(width, height) / 2)
            accent: preview.accent
            tint: preview.coverTint && preview.kind === "card"
            artUrl: preview.kind === "card" ? preview.player.artUrl : ""
            pointer: card.lastPointer
            pointerActive: hover.hovered && !preview.showsLiquid
            dark: preview.darkGlass
        }

        Item {
            id: stage
            anchors.fill: parent
            anchors.margins: Math.round(Math.max(Kirigami.Units.largeSpacing, Math.min(width, height) * 0.06))

            Kirigami.Theme.inherit: false
            Kirigami.Theme.textColor: preview.glassText

            // The preview is smaller than a real widget, so its content is laid out at a real
            // widget's size and scaled down; otherwise the card would fit itself as "tiny".
            readonly property real contentScale: Math.min(1, height / 210)

            Loader {
                width: stage.width / stage.contentScale
                height: stage.height / stage.contentScale
                scale: stage.contentScale
                transformOrigin: Item.TopLeft
                sourceComponent: preview.kind === "list" ? listSample : cardSample
            }
        }
    }

    Component {
        id: cardSample
        MediaCard {
            player: preview.player
            chipModel: sampleRows
            blocksSpec: preview.cardBlocks
            layoutMode: preview.cardLayout
            look: preview.look
            accent: preview.accent
            textColor: preview.textColor
            spacing: Math.round(Kirigami.Units.smallSpacing * 1.5)
            pointer: Qt.point((card.lastPointer.x - stage.x) / stage.contentScale, (card.lastPointer.y - stage.y) / stage.contentScale)
            pointerHovered: hover.hovered
        }
    }

    Component {
        id: listSample
        SourceList {
            rows: sampleRows
            samplePlayers: preview.players
            blocksSpec: preview.rowBlocks
            showOthers: false
            accent: preview.accent
            textColor: preview.textColor
            look: preview.look
        }
    }

    // ---- Sample tracks ----
    // Made-up tracks with drawn covers, shaped like an MprisPlayer as far as the views use it.
    component SamplePlayer: QtObject {
        property string identity
        property string track
        property string artist
        property string album
        property url artUrl
        property color tint
        property bool playing: false
        property real length: 0
        property real position: 0
        property real volume: 0.7
        readonly property bool canControl: true
        readonly property bool canPlay: true
        readonly property bool canPause: true
        readonly property bool canGoNext: true
        readonly property bool canGoPrevious: true
        readonly property bool canSeek: true
        readonly property bool canRaise: false
        signal metadataChanged()
        function currentPosition() { return position; }
        function playPause() { playing = !playing; }
        function next() {}
        function previous() {}
        function raise() {}
        function setPosition(to) { position = to; }
        function setVolume(to) { volume = to; }
    }

    /// An SVG cover: two colours, a sun and a horizon, so each sample looks like an album.
    function cover(top, bottom, sun) {
        const svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 120 120'>"
            + "<defs><linearGradient id='g' x1='0' y1='0' x2='0' y2='1'>"
            + "<stop offset='0' stop-color='" + top + "'/><stop offset='1' stop-color='" + bottom + "'/>"
            + "</linearGradient></defs>"
            + "<rect width='120' height='120' fill='url(#g)'/>"
            + "<circle cx='60' cy='66' r='26' fill='" + sun + "'/>"
            + "<rect y='74' width='120' height='46' fill='" + bottom + "' opacity='0.85'/>"
            + "<rect x='18' y='86' width='84' height='3' rx='1.5' fill='" + sun + "' opacity='0.6'/>"
            + "<rect x='32' y='96' width='56' height='3' rx='1.5' fill='" + sun + "' opacity='0.4'/>"
            + "</svg>";
        return "data:image/svg+xml;utf8," + encodeURIComponent(svg);
    }

    readonly property list<SamplePlayer> players: [
        SamplePlayer {
            identity: "Elisa"
            track: "Low Tide Lanterns"
            artist: "Marlow & the Quiet Hours"
            album: "Saltwater Radio"
            artUrl: preview.cover("#1f3b57", "#0d1b2a", "#ff8a3d")
            tint: "#ff8a3d"
            playing: true
            length: 214000000
            position: 83000000
        },
        SamplePlayer {
            identity: "Spotify"
            track: "Paper Satellites"
            artist: "Juno Vale"
            album: "Night Shift"
            artUrl: preview.cover("#3b1f5c", "#160a26", "#e06bf5")
            tint: "#c86bfa"
            length: 187000000
            position: 41000000
        },
        SamplePlayer {
            identity: "Firefox"
            track: "Why Moss Grows North"
            artist: "The Long Read"
            album: ""
            artUrl: preview.cover("#1d4a3a", "#0a1f18", "#7be0a8")
            tint: "#3ecf8e"
            length: 1520000000
            position: 610000000
        }
    ]

    // The card's track is the best row, so its chip hides and the others show.
    function markBest() {
        for (let i = 0; i < sampleRows.count; ++i) {
            sampleRows.setProperty(i, "best", i === sampleIndex);
            sampleRows.setProperty(i, "playing", i === sampleIndex);
        }
    }
    onSampleChanged: markBest()
    Component.onCompleted: markBest()

    ListModel {
        id: sampleRows
        ListElement { key: "elisa"; name: "Elisa"; iconName: "elisa"; playing: true; best: true }
        ListElement { key: "spotify"; name: "Spotify"; iconName: "spotify-client"; playing: false; best: false }
        ListElement { key: "firefox"; name: "Firefox"; iconName: "firefox"; playing: false; best: false }
    }
}
