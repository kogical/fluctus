// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Appearance page: style, glass and the panel bar look, with a live preview of both the widget
// card and a top panel in the header.
// Kogical.FluctusGlass is only reached through GlassProfileSettings.qml (a Loader), so the page
// works without Fluctus Glass installed.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

KCM.SimpleKCM {
    id: page

    property alias cfg_widgetStyle: styleCombo.currentIndex
    property alias cfg_surfaceMaterial: materialCombo.currentIndex
    property string cfg_glassProfile: '{"preset":"global"}'
    property alias cfg_cornerRadius: radiusSlider.value
    property alias cfg_panelIndicatorStyle: panelIndicatorCombo.currentIndex
    property alias cfg_panelColorStyle: panelColorCombo.currentIndex
    property alias cfg_panelBackgroundStyle: panelBgCombo.currentIndex
    property alias cfg_showPercentageInPanel: showPctCheck.checked
    property alias cfg_showChargingIconInPanel: showChargingCheck.checked
    property alias cfg_panelDeviceNameMode: panelNameCombo.currentIndex
    property alias cfg_showAllBatteriesInPanel: showAllCheck.checked
    property alias cfg_panelMaxDevices: maxDevicesSpin.value
    property alias cfg_panelScale: panelScaleSlider.value
    property alias cfg_panelSpacing: panelSpacingSlider.value
    property string cfg_activePreset

    readonly property bool liquidAvailable: Plasmoid.glassEffectState === 2
    readonly property var styleDescriptions: [
        i18n("A title and a list: every device with its charge on a slim bar."),
        i18n("A grid of charge rings with the device in the middle, like the Batteries widget on macOS.")
    ]
    readonly property var materialDescriptions: [
        i18n("Clear glass whose curved edge bends what is behind it, like macOS Tahoe."),
        i18n("Dense, softly blurred glass with a crisp outline, the look of macOS before Liquid Glass. Works without Fluctus Glass."),
        i18n("Your Plasma theme's widget background.")
    ]
    readonly property var panelIndicatorDescriptions: [
        i18n("Shows charge rings when Layout is Rings, and battery capsules when Layout is List."),
        i18n("A horizontal battery icon that fills to each device's charge level."),
        i18n("A miniature charge ring with the device's icon inside."),
        i18n("Each device's own icon, colored by its battery state."),
        i18n("Just the percentage text, for a minimal panel.")
    ]
    readonly property var panelColorDescriptions: [
        i18n("Green for healthy charge, yellow when low, and red when critical, matching the widget."),
        i18n("Matches your panel's text color normally, and switches to green, yellow, or red when charging or low."),
        i18n("Always matches your panel's text color.")
    ]
    readonly property var panelBgDescriptions: [
        i18n("Sits directly on the panel with only a subtle hover highlight."),
        i18n("A softly tinted pill behind the indicator, rounded by Corner roundness above."),
        i18n("A higher-contrast frosted pill with a crisp outline, rounded by Corner roundness above.")
    ]
    readonly property var panelNameDescriptions: [
        i18n("Shows the device name only in tall horizontal panels (44 px or taller)."),
        i18n("Always shows the primary device name next to or below its percentage."),
        i18n("Never shows the device name in the panel.")
    ]

    // Editing the look by hand means the widget no longer matches a named preset.
    function markCustom() {
        cfg_activePreset = "";
    }

    header: ColumnLayout {
        spacing: 0

        BatteryPreview {
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 11.5
            widgetStyle: styleCombo.currentIndex
            material: materialCombo.currentIndex
            cornerRadius: radiusSlider.value
            wallpaper: lightWallpaperSwitch.checked ? 1 : 0
            liquidAvailable: page.liquidAvailable

            showPanelPreview: true
            panelIndicatorStyle: panelIndicatorCombo.currentIndex
            panelColorStyle: panelColorCombo.currentIndex
            panelBackgroundStyle: panelBgCombo.currentIndex
            showPercentageInPanel: showPctCheck.checked
            showChargingIconInPanel: showChargingCheck.checked
            panelDeviceNameMode: panelNameCombo.currentIndex
            showAllBatteriesInPanel: showAllCheck.checked
            panelMaxDevices: maxDevicesSpin.value
            panelScale: Math.round(panelScaleSlider.value)
            panelSpacing: Math.round(panelSpacingSlider.value)
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.largeSpacing
            Layout.rightMargin: Kirigami.Units.largeSpacing
            Layout.topMargin: Kirigami.Units.smallSpacing
            Layout.bottomMargin: Kirigami.Units.smallSpacing

            QQC2.Label {
                Layout.fillWidth: true
                text: i18n("Preview of the panel bar and widget with sample devices on a sample wallpaper.")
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
    }

    Kirigami.FormLayout {
        // ---------------------------------------------------------------------
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Style")
        }

        QQC2.ComboBox {
            id: styleCombo
            Kirigami.FormData.label: i18n("Layout:")
            model: [i18n("List"), i18n("Rings")]
            onActivated: page.markCustom()
        }

        ConfigHint {
            text: page.styleDescriptions[Math.max(0, styleCombo.currentIndex)]
        }

        // ---------------------------------------------------------------------
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Glass")
        }

        QQC2.ComboBox {
            id: materialCombo
            Kirigami.FormData.label: i18n("Material:")
            model: [i18n("Liquid Glass"), i18n("Frosted"), i18n("Plasma theme")]
            onActivated: page.markCustom()
        }

        ConfigHint {
            text: page.materialDescriptions[Math.max(0, materialCombo.currentIndex)]
        }

        GlassEffectNotice {
            visible: materialCombo.currentIndex === 0 && effectState !== 2
            liquidChosen: true
        }

        Loader {
            id: glassLook
            visible: materialCombo.currentIndex === 0 && status !== Loader.Error
            Kirigami.FormData.label: i18n("Liquid Glass look:")
            source: "GlassProfileSettings.qml"
            onLoaded: {
                item.profile = Qt.binding(() => page.cfg_glassProfile);
                item.edited.connect(json => {
                    page.cfg_glassProfile = json;
                    page.markCustom();
                });
            }
        }

        ConfigHint {
            visible: materialCombo.currentIndex === 0
            text: glassLook.status === Loader.Error
                ? i18n("Fine-tuning Liquid Glass needs Fluctus Glass installed.")
                : i18n("Strength, frost and color of the glass. “Same as everywhere else” follows Fluctus Glass's own settings.")
        }

        ConfigSlider {
            id: radiusSlider
            visible: materialCombo.currentIndex !== 2 || panelBgCombo.currentIndex !== 0
            Kirigami.FormData.label: i18n("Corner roundness:")
            from: 0
            to: 36
            stepSize: 1
            format: function(v) { return i18n("%1 px", Math.round(v)); }
            onMoved: page.markCustom()
        }

        // ---------------------------------------------------------------------
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("In the Panel")
        }

        QQC2.ComboBox {
            id: panelIndicatorCombo
            Kirigami.FormData.label: i18n("Indicator:")
            model: [
                i18n("Match widget layout"),
                i18n("Battery capsule"),
                i18n("Charge ring"),
                i18n("Device icon"),
                i18n("Percentage only")
            ]
        }

        ConfigHint {
            text: page.panelIndicatorDescriptions[Math.max(0, panelIndicatorCombo.currentIndex)]
        }

        QQC2.ComboBox {
            id: panelColorCombo
            Kirigami.FormData.label: i18n("Colors:")
            model: [
                i18n("Health colors"),
                i18n("Theme color with alerts"),
                i18n("Monochrome")
            ]
        }

        ConfigHint {
            text: page.panelColorDescriptions[Math.max(0, panelColorCombo.currentIndex)]
        }

        QQC2.ComboBox {
            id: panelBgCombo
            Kirigami.FormData.label: i18n("Background:")
            model: [
                i18n("None"),
                i18n("Subtle pill"),
                i18n("Frosted pill")
            ]
        }

        ConfigHint {
            text: page.panelBgDescriptions[Math.max(0, panelBgCombo.currentIndex)]
        }

        QQC2.CheckBox {
            id: showPctCheck
            Kirigami.FormData.label: i18n("Show:")
            text: i18n("Percentage next to the indicator")
            enabled: panelIndicatorCombo.currentIndex !== 4
        }

        QQC2.CheckBox {
            id: showChargingCheck
            text: i18n("Charging bolt while plugged in")
        }

        QQC2.CheckBox {
            id: showAllCheck
            text: i18n("Multiple devices in the panel")
        }

        QQC2.SpinBox {
            id: maxDevicesSpin
            Kirigami.FormData.label: i18n("Max devices:")
            from: 2
            to: 6
            enabled: showAllCheck.checked
        }

        ConfigHint {
            visible: showAllCheck.checked
            text: i18n("Shows up to %1 connected devices in the order chosen on the Devices page.", maxDevicesSpin.value)
        }

        QQC2.ComboBox {
            id: panelNameCombo
            Kirigami.FormData.label: i18n("Device name:")
            model: [i18n("Automatic"), i18n("Always"), i18n("Never")]
            enabled: !showAllCheck.checked
        }

        ConfigHint {
            visible: !showAllCheck.checked
            text: page.panelNameDescriptions[Math.max(0, panelNameCombo.currentIndex)]
        }

        ConfigSlider {
            id: panelScaleSlider
            Kirigami.FormData.label: i18n("Size:")
            from: 75
            to: 130
            stepSize: 5
            format: function(v) { return i18n("%1%", Math.round(v)); }
        }

        ConfigSlider {
            id: panelSpacingSlider
            Kirigami.FormData.label: i18n("Spacing:")
            from: 50
            to: 180
            stepSize: 10
            format: function(v) { return i18n("%1%", Math.round(v)); }
        }
    }
}
