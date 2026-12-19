// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// One app's volume: its PulseAudio streams when the app has any (`app`), else the player's own
// MPRIS volume. The speaker icon mutes.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid

RowLayout {
    id: volume

    /// An MprisPlayer, or null for an app that is not a media source.
    property var player: null
    /// An AudioApp; looked up for `player` when not given.
    property var app: player && player.busName !== undefined && Plasmoid.audio
        ? (Plasmoid.audio.revision, Plasmoid.audio.appFor(player)) : null
    property color textColor: Kirigami.Theme.textColor
    property bool compact: false

    readonly property bool usesStream: app !== null
    readonly property real level: usesStream ? app.volume : (player ? player.volume : 0)
    readonly property bool muted: usesStream && app.muted

    spacing: Kirigami.Units.smallSpacing

    QQC2.ToolButton {
        Layout.preferredWidth: Kirigami.Units.iconSizes.small + Kirigami.Units.smallSpacing * 2
        Layout.preferredHeight: Layout.preferredWidth
        enabled: volume.usesStream
        icon.name: volume.muted || volume.level <= 0 ? "audio-volume-muted"
            : (volume.level < 0.34 ? "audio-volume-low" : (volume.level < 0.67 ? "audio-volume-medium" : "audio-volume-high"))
        icon.color: volume.textColor
        display: QQC2.AbstractButton.IconOnly
        text: volume.muted ? i18n("Unmute") : i18n("Mute")
        onClicked: volume.app.muted = !volume.app.muted
    }

    QQC2.Slider {
        id: slider
        Layout.fillWidth: true
        Layout.preferredWidth: volume.compact ? Kirigami.Units.gridUnit * 4 : -1
        from: 0
        to: 1
        stepSize: 0.01
        enabled: volume.usesStream || (volume.player !== null && volume.player.canControl)
        onMoved: {
            if (volume.usesStream) {
                volume.app.volume = value;
            } else if (volume.player) {
                volume.player.setVolume(value);
            }
        }
        // Follows outside changes, but not while the user drags.
        Binding on value {
            value: volume.level
            when: !slider.pressed
            restoreMode: Binding.RestoreNone
        }
    }
}
