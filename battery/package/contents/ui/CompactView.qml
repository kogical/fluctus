// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Adaptive panel representation: scales cleanly from tiny 22-32px bars up to tall/vertical panels,
// honoring the user's panel indicator style, colors, pill surface, scale, spacing, and multi-device
// settings.
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid

MouseArea {
    id: compact

    required property var devicesModel
    required property bool isVertical
    required property var toggleExpanded

    readonly property var metrics: Plasmoid.layoutMetrics(
        Math.max(1, width),
        Math.max(1, height),
        true,
        isVertical
    )

    hoverEnabled: true
    acceptedButtons: Qt.LeftButton | Qt.MiddleButton
    onClicked: function(mouse) {
        if (mouse.button === Qt.MiddleButton) {
            Plasmoid.refresh();
        } else {
            compact.toggleExpanded();
        }
    }

    Layout.minimumWidth: isVertical ? Kirigami.Units.iconSizes.small : Math.max(Kirigami.Units.iconSizes.small, content.implicitWidth)
    Layout.minimumHeight: isVertical ? Math.max(Kirigami.Units.iconSizes.small, content.implicitHeight) : Kirigami.Units.iconSizes.small
    Layout.preferredWidth: isVertical ? -1 : content.implicitWidth
    Layout.preferredHeight: isVertical ? content.implicitHeight : -1

    PanelContent {
        id: content
        anchors.fill: parent
        model: compact.devicesModel
        summary: compact.devicesModel
        isVertical: compact.isVertical
        hovered: compact.containsMouse
        metrics: compact.metrics

        widgetStyle: Plasmoid.configuration.widgetStyle
        indicatorStyle: Plasmoid.configuration.panelIndicatorStyle
        colorStyle: Plasmoid.configuration.panelColorStyle
        backgroundStyle: Plasmoid.configuration.panelBackgroundStyle
        cornerRadius: Plasmoid.configuration.cornerRadius
        showPercentage: Plasmoid.configuration.showPercentageInPanel
        showChargingIcon: Plasmoid.configuration.showChargingIconInPanel
        deviceNameMode: Plasmoid.configuration.panelDeviceNameMode
        showAllBatteries: Plasmoid.configuration.showAllBatteriesInPanel
        maxDevices: Plasmoid.configuration.panelMaxDevices
        scaleFactor: Plasmoid.configuration.panelScale / 100.0
        spacingFactor: Plasmoid.configuration.panelSpacing / 100.0
    }
}
