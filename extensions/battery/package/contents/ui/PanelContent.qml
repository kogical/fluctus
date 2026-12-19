// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Shared panel representation rendered both in the live taskbar panel (CompactView.qml)
// and in the live settings preview (BatteryPreview.qml). Supports single or multi-device
// display, capsule/ring/icon/text styles, health or monochrome colors, optional pill surfaces,
// and horizontal or vertical panels.
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

import "Style.js" as Style

Item {
    id: panel

    required property var model
    required property var summary
    property bool isVertical: false
    property bool hovered: false

    /// 0 = List, 1 = Rings (used when indicatorStyle === 0 "Match layout")
    property int widgetStyle: 0
    /// 0 = Match layout, 1 = Battery capsule, 2 = Charge ring, 3 = Device icon, 4 = Percentage only
    property int indicatorStyle: 0
    /// 0 = Health colors, 1 = Theme with alerts, 2 = Monochrome
    property int colorStyle: 0
    /// 0 = None (hover only), 1 = Subtle pill, 2 = Frosted pill
    property int backgroundStyle: 0
    property real cornerRadius: 22
    property bool showPercentage: true
    property bool showChargingIcon: true
    /// 0 = Automatic (tall horizontal panels), 1 = Always, 2 = Never
    property int deviceNameMode: 0
    property bool showAllBatteries: true
    property int maxDevices: 4
    property real scaleFactor: 1.0
    property real spacingFactor: 1.0

    property var metrics: ({
        iconSize: 18,
        fontSizePx: 12,
        subFontSizePx: 10,
        padding: 4,
        spacing: 5,
        cornerRadius: 8,
        showSecondaryLabel: false
    })

    readonly property bool dark: Style.isDark(Kirigami.Theme.textColor)
    readonly property int effectiveIndicator: indicatorStyle === 0
        ? (widgetStyle === 1 ? 2 : 1)
        : indicatorStyle
    readonly property bool effectiveShowPercentage: showPercentage || effectiveIndicator === 4
    readonly property bool showMulti: showAllBatteries && summary && summary.batteryCount > 1

    readonly property real scaledIconSize: Math.max(12, Math.round(metrics.iconSize * scaleFactor))
    readonly property real scaledRingSize: Math.max(16, Math.round(metrics.iconSize * 1.18 * scaleFactor))
    readonly property real scaledFontSize: Math.max(9, Math.round(metrics.fontSizePx * scaleFactor))
    readonly property real scaledSubFontSize: Math.max(8, Math.round(metrics.subFontSizePx * scaleFactor))
    readonly property real scaledSpacing: Math.max(2, Math.round(metrics.spacing * spacingFactor))
    readonly property real scaledChipGap: Math.max(4, Math.round(metrics.spacing * 1.6 * spacingFactor))
    readonly property real horizontalPadding: backgroundStyle > 0
        ? Math.max(6, Math.round(metrics.padding * 1.8))
        : Math.max(2, Math.round(metrics.padding))
    readonly property real verticalPadding: Math.max(2, Math.round(metrics.padding))

    readonly property bool showNameInSingle: {
        if (isVertical || !summary || !summary.hasAnyBattery || summary.primaryName.length === 0) {
            return false;
        }
        if (deviceNameMode === 1) {
            return true;
        }
        if (deviceNameMode === 2) {
            return false;
        }
        return Boolean(metrics.showSecondaryLabel);
    }
    readonly property bool stackNameBelow: showNameInSingle && Boolean(metrics.showSecondaryLabel)
    readonly property bool inlineName: showNameInSingle && !stackNameBelow

    implicitWidth: Math.ceil((contentLoader.item ? contentLoader.item.implicitWidth : 0) + horizontalPadding * 2)
    implicitHeight: Math.ceil((contentLoader.item ? contentLoader.item.implicitHeight : 0) + verticalPadding * 2)

    // Background pill / hover highlight
    Rectangle {
        id: pill
        anchors.fill: parent
        anchors.margins: panel.backgroundStyle === 0
            ? Math.max(1, Math.round(panel.metrics.padding * 0.35))
            : Math.max(1, Math.round(panel.metrics.padding * 0.25))
        radius: Math.min(panel.cornerRadius, Math.min(width, height) * 0.5)
        color: {
            if (panel.backgroundStyle === 2) {
                return Style.alpha(Kirigami.Theme.textColor,
                    (panel.dark ? 0.16 : 0.12) + (panel.hovered ? 0.06 : 0.0));
            }
            if (panel.backgroundStyle === 1) {
                return Style.alpha(Kirigami.Theme.textColor,
                    (panel.dark ? 0.09 : 0.07) + (panel.hovered ? 0.06 : 0.0));
            }
            return Style.alpha(Kirigami.Theme.textColor, panel.hovered ? 0.10 : 0.0);
        }
        border.width: panel.backgroundStyle > 0 ? 1 : 0
        border.color: {
            if (panel.backgroundStyle === 2) {
                return Style.alpha(Kirigami.Theme.textColor, panel.dark ? 0.24 : 0.18);
            }
            if (panel.backgroundStyle === 1) {
                return Style.alpha(Kirigami.Theme.textColor, panel.dark ? 0.13 : 0.10);
            }
            return "transparent";
        }
        Behavior on color {
            ColorAnimation { duration: Kirigami.Units.veryShortDuration }
        }
    }

    Loader {
        id: contentLoader
        anchors.centerIn: parent
        sourceComponent: panel.showMulti
            ? (panel.isVertical ? verticalMultiComponent : horizontalMultiComponent)
            : (panel.isVertical ? verticalSingleComponent : horizontalSingleComponent)
    }

    // ---- Reusable single-device indicator glyph --------------------------
    component IndicatorGlyph : Item {
        id: glyphHost
        property real percentage: 0
        property bool hasPercentage: false
        property bool charging: false
        property string severity: "unknown"
        property string categoryIcon: "battery-missing-symbolic"

        readonly property int kind: panel.effectiveIndicator

        visible: kind !== 4 || !hasPercentage
        implicitWidth: {
            if (kind === 1) {
                return Math.round(panel.scaledIconSize * 1.55);
            }
            if (kind === 2) {
                return panel.scaledRingSize;
            }
            return panel.scaledIconSize;
        }
        implicitHeight: kind === 2 ? panel.scaledRingSize : panel.scaledIconSize

        BatteryCapsule {
            anchors.fill: parent
            visible: glyphHost.kind === 1
            percentage: glyphHost.percentage
            hasPercentage: glyphHost.hasPercentage
            charging: glyphHost.charging
            severity: glyphHost.severity
            colorStyle: panel.colorStyle
            showChargingBolt: panel.showChargingIcon
        }

        BatteryRing {
            anchors.fill: parent
            visible: glyphHost.kind === 2
            percentage: glyphHost.percentage
            hasPercentage: glyphHost.hasPercentage
            charging: glyphHost.charging
            severity: glyphHost.severity
            iconName: glyphHost.categoryIcon
            dimmed: !glyphHost.hasPercentage
            strokeRatio: 0.135
            colorStyle: panel.colorStyle
            showChargingBolt: panel.showChargingIcon
        }

        Kirigami.Icon {
            anchors.fill: parent
            visible: glyphHost.kind === 3 || (glyphHost.kind === 4 && !glyphHost.hasPercentage)
            source: glyphHost.hasPercentage ? glyphHost.categoryIcon : "battery-missing-symbolic"
            isMask: true
            color: glyphHost.hasPercentage
                ? Style.panelColor(glyphHost.severity, panel.colorStyle, Kirigami.Theme.textColor, panel.dark)
                : Style.alpha(Kirigami.Theme.textColor, 0.55)
        }
    }

    // ---- Single device (horizontal) --------------------------------------
    Component {
        id: horizontalSingleComponent

        RowLayout {
            spacing: panel.scaledSpacing

            IndicatorGlyph {
                Layout.alignment: Qt.AlignVCenter
                visible: panel.effectiveIndicator !== 4 || !panel.summary.hasAnyBattery
                percentage: panel.summary.primaryPercentage
                hasPercentage: panel.summary.hasPrimaryPercentage
                charging: panel.summary.primaryCharging
                severity: panel.summary.primarySeverity
                categoryIcon: panel.summary.hasAnyBattery
                    ? panel.summary.primaryCategoryIcon
                    : "battery-missing-symbolic"
            }

            ColumnLayout {
                visible: panel.summary.hasAnyBattery && (panel.effectiveShowPercentage || panel.showNameInSingle || (panel.showChargingIcon && panel.summary.primaryCharging && panel.effectiveIndicator >= 3))
                spacing: 0
                Layout.alignment: Qt.AlignVCenter

                RowLayout {
                    spacing: Math.max(2, Math.round(panel.scaledSpacing * 0.6))

                    Text {
                        visible: panel.effectiveShowPercentage
                        text: panel.summary.primaryPercentageText
                        color: Style.panelTextColor(
                            panel.summary.primarySeverity,
                            panel.colorStyle,
                            Kirigami.Theme.textColor,
                            panel.dark
                        )
                        font.pixelSize: panel.scaledFontSize
                        font.weight: Font.DemiBold
                        font.features: ({ "tnum": 1 })
                        verticalAlignment: Text.AlignVCenter
                    }

                    Kirigami.Icon {
                        visible: panel.showChargingIcon
                            && panel.summary.primaryCharging
                            && (panel.effectiveIndicator === 3 || panel.effectiveIndicator === 4)
                        source: "battery-charging-symbolic"
                        Layout.preferredWidth: Math.max(10, Math.round(panel.scaledFontSize * 0.92))
                        Layout.preferredHeight: Layout.preferredWidth
                        isMask: true
                        color: Style.panelColor("charging", panel.colorStyle, Kirigami.Theme.textColor, panel.dark)
                    }

                    Text {
                        visible: panel.inlineName
                        text: panel.summary.primaryName
                        color: Style.alpha(Kirigami.Theme.textColor, 0.72)
                        font.pixelSize: panel.scaledSubFontSize
                        elide: Text.ElideRight
                        Layout.maximumWidth: Kirigami.Units.gridUnit * 6
                        verticalAlignment: Text.AlignVCenter
                    }
                }

                Text {
                    visible: panel.stackNameBelow
                    text: panel.summary.primaryName
                    color: Style.alpha(Kirigami.Theme.textColor, 0.72)
                    font.pixelSize: panel.scaledSubFontSize
                    elide: Text.ElideRight
                    Layout.maximumWidth: Kirigami.Units.gridUnit * 7
                }
            }
        }
    }

    // ---- Single device (vertical) ----------------------------------------
    Component {
        id: verticalSingleComponent

        ColumnLayout {
            spacing: Math.max(2, Math.round(panel.scaledSpacing * 0.6))

            IndicatorGlyph {
                Layout.alignment: Qt.AlignHCenter
                visible: panel.effectiveIndicator !== 4 || !panel.summary.hasAnyBattery
                percentage: panel.summary.primaryPercentage
                hasPercentage: panel.summary.hasPrimaryPercentage
                charging: panel.summary.primaryCharging
                severity: panel.summary.primarySeverity
                categoryIcon: panel.summary.hasAnyBattery
                    ? panel.summary.primaryCategoryIcon
                    : "battery-missing-symbolic"
            }

            RowLayout {
                visible: panel.summary.hasAnyBattery && (panel.effectiveShowPercentage || (panel.showChargingIcon && panel.summary.primaryCharging && panel.effectiveIndicator >= 3))
                Layout.alignment: Qt.AlignHCenter
                spacing: 1

                Text {
                    visible: panel.effectiveShowPercentage
                    text: panel.summary.primaryPercentageText
                    color: Style.panelTextColor(
                        panel.summary.primarySeverity,
                        panel.colorStyle,
                        Kirigami.Theme.textColor,
                        panel.dark
                    )
                    font.pixelSize: panel.scaledFontSize
                    font.weight: Font.DemiBold
                    font.features: ({ "tnum": 1 })
                }

                Kirigami.Icon {
                    visible: panel.showChargingIcon
                        && panel.summary.primaryCharging
                        && (panel.effectiveIndicator === 3 || panel.effectiveIndicator === 4)
                    source: "battery-charging-symbolic"
                    Layout.preferredWidth: Math.max(9, Math.round(panel.scaledFontSize * 0.85))
                    Layout.preferredHeight: Layout.preferredWidth
                    isMask: true
                    color: Style.panelColor("charging", panel.colorStyle, Kirigami.Theme.textColor, panel.dark)
                }
            }
        }
    }

    // ---- Multiple devices (horizontal) -----------------------------------
    Component {
        id: horizontalMultiComponent

        RowLayout {
            spacing: panel.scaledChipGap

            Repeater {
                model: panel.model

                delegate: RowLayout {
                    id: hChip
                    required property int index
                    required property bool powerAvailable
                    required property string categoryIcon
                    required property real percentage
                    required property bool hasPercentage
                    required property string percentageText
                    required property bool isCharging
                    required property string severity

                    visible: powerAvailable && index < panel.maxDevices
                    spacing: Math.max(2, Math.round(panel.scaledSpacing * 0.75))

                    IndicatorGlyph {
                        Layout.alignment: Qt.AlignVCenter
                        visible: panel.effectiveIndicator !== 4
                        percentage: hChip.percentage
                        hasPercentage: hChip.hasPercentage
                        charging: hChip.isCharging
                        severity: hChip.severity
                        categoryIcon: hChip.categoryIcon
                    }

                    Text {
                        visible: panel.effectiveShowPercentage
                        text: hChip.percentageText
                        color: Style.panelTextColor(
                            hChip.severity,
                            panel.colorStyle,
                            Kirigami.Theme.textColor,
                            panel.dark
                        )
                        font.pixelSize: panel.scaledFontSize
                        font.weight: Font.DemiBold
                        font.features: ({ "tnum": 1 })
                        verticalAlignment: Text.AlignVCenter
                    }

                    Kirigami.Icon {
                        visible: panel.showChargingIcon
                            && hChip.isCharging
                            && (panel.effectiveIndicator === 3 || panel.effectiveIndicator === 4)
                        source: "battery-charging-symbolic"
                        Layout.preferredWidth: Math.max(9, Math.round(panel.scaledFontSize * 0.88))
                        Layout.preferredHeight: Layout.preferredWidth
                        isMask: true
                        color: Style.panelColor("charging", panel.colorStyle, Kirigami.Theme.textColor, panel.dark)
                    }
                }
            }
        }
    }

    // ---- Multiple devices (vertical) -------------------------------------
    Component {
        id: verticalMultiComponent

        ColumnLayout {
            spacing: Math.max(4, Math.round(panel.scaledChipGap * 0.8))

            Repeater {
                model: panel.model

                delegate: ColumnLayout {
                    id: vChip
                    required property int index
                    required property bool powerAvailable
                    required property string categoryIcon
                    required property real percentage
                    required property bool hasPercentage
                    required property string percentageText
                    required property bool isCharging
                    required property string severity

                    visible: powerAvailable && index < panel.maxDevices
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 1

                    IndicatorGlyph {
                        Layout.alignment: Qt.AlignHCenter
                        visible: panel.effectiveIndicator !== 4
                        percentage: vChip.percentage
                        hasPercentage: vChip.hasPercentage
                        charging: vChip.isCharging
                        severity: vChip.severity
                        categoryIcon: vChip.categoryIcon
                    }

                    Text {
                        visible: panel.effectiveShowPercentage
                        Layout.alignment: Qt.AlignHCenter
                        text: vChip.percentageText
                        color: Style.panelTextColor(
                            vChip.severity,
                            panel.colorStyle,
                            Kirigami.Theme.textColor,
                            panel.dark
                        )
                        font.pixelSize: Math.max(8, Math.round(panel.scaledFontSize * 0.92))
                        font.weight: Font.DemiBold
                        font.features: ({ "tnum": 1 })
                    }
                }
            }
        }
    }
}
