// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Compact panel representation: renders the active mascot sprite with an optional subtle badge
// when updates or critical CVEs are waiting. Left-click opens the popup; middle-click re-checks.
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid

import "Style.js" as Style

MouseArea {
    id: compact

    required property bool isVertical
    required property var toggleExpanded

    readonly property real iconDim: Math.max(
        Kirigami.Units.iconSizes.small,
        Math.min(isVertical ? width : height, Kirigami.Units.iconSizes.large)
    )
    readonly property bool showBadge: Plasmoid.configuration.showBadgeInPanel
        && (Plasmoid.totalPendingCount > 0 || Plasmoid.isUpdatingNow || Plasmoid.rebootRequired)

    hoverEnabled: true
    acceptedButtons: Qt.LeftButton | Qt.MiddleButton
    onClicked: function(mouse) {
        if (mouse.button === Qt.MiddleButton) {
            Plasmoid.checkNow();
        } else {
            compact.toggleExpanded();
        }
    }

    Layout.minimumWidth: Kirigami.Units.iconSizes.small
    Layout.minimumHeight: Kirigami.Units.iconSizes.small
    Layout.preferredWidth: isVertical ? -1 : Math.max(iconDim + 4, Kirigami.Units.iconSizes.smallMedium)
    Layout.preferredHeight: isVertical ? Math.max(iconDim + 4, Kirigami.Units.iconSizes.smallMedium) : -1

    Rectangle {
        anchors.fill: parent
        radius: Math.min(width, height) * 0.25
        color: compact.containsMouse ? Qt.alpha(Kirigami.Theme.highlightColor, 0.16) : "transparent"
        Behavior on color { ColorAnimation { duration: 120 } }
    }

    MascotView {
        id: mascot
        anchors.centerIn: parent
        width: Math.max(16, Math.min(parent.width, parent.height) - 4)
        height: width
        sourceUrl: Plasmoid.activeSpriteUrl
        animatedSource: Plasmoid.activeSpriteAnimated
        pixelArt: Plasmoid.activeSpritePixelArt
        animateMotion: Plasmoid.configuration.animateMascot
        moodKey: Plasmoid.moodKey
    }

    Rectangle {
        visible: compact.showBadge
        anchors.right: mascot.right
        anchors.bottom: mascot.bottom
        anchors.rightMargin: -2
        anchors.bottomMargin: -2
        width: Math.max(14, badgeLabel.implicitWidth + 6)
        height: 14
        radius: 7
        color: Style.statusColor(
            Plasmoid.mood,
            Plasmoid.criticalCveCount,
            Plasmoid.highCveCount,
            Plasmoid.circuitBreakerTripped,
            Style.isDark(Kirigami.Theme.textColor),
            Plasmoid.rebootRequired && Plasmoid.totalPendingCount === 0 && !Plasmoid.isUpdatingNow,
            Plasmoid.packColors
        )
        border.width: 1
        border.color: Kirigami.Theme.backgroundColor

        Text {
            id: badgeLabel
            anchors.centerIn: parent
            text: {
                if (Plasmoid.isUpdatingNow) {
                    return "↓";
                }
                if (Plasmoid.totalPendingCount === 0 && Plasmoid.rebootRequired) {
                    return "↻";
                }
                return Plasmoid.totalPendingCount > 99 ? "99+" : String(Plasmoid.totalPendingCount);
            }
            color: (Plasmoid.totalPendingCount === 0 && Plasmoid.rebootRequired && !Plasmoid.isUpdatingNow)
                ? "#1c1c1e"
                : "#ffffff"
            font.pixelSize: 9
            font.bold: true
        }
    }
}
