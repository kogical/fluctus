// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Appearance page: the look, the cover tint, and the glass the widget sits on, with a live
// preview of the card in the header.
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

    property alias cfg_look: lookCombo.currentIndex
    property alias cfg_coverTint: tintCheck.checked
    property alias cfg_surfaceMaterial: materialCombo.currentIndex
    property string cfg_glassProfile: '{"preset":"global"}'
    property alias cfg_cornerRadius: radiusSlider.value
    property string cfg_activePreset

    readonly property bool liquidAvailable: Plasmoid.glassEffectState === 2

    // Editing what a preset sets means the widget no longer matches it.
    function markCustom() {
        cfg_activePreset = "";
    }

    header: ColumnLayout {
        spacing: 0

        MediaPreview {
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 11
            kind: "card"
            look: lookCombo.currentIndex
            coverTint: tintCheck.checked
            material: materialCombo.currentIndex
            cornerRadius: radiusSlider.value
            cardBlocks: Plasmoid.configuration.cardBlocks
            cardLayout: Plasmoid.configuration.cardLayout
            rowBlocks: Plasmoid.configuration.rowBlocks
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
                text: i18n("Preview with a sample track on a sample wallpaper. Hover it to see the light.")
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

    readonly property var lookDescriptions: [
        i18n("Clear glass washed with the cover's color, a light that follows the pointer, and a cover that tilts towards it."),
        i18n("The cover itself, blurred, fills the widget behind light text."),
        i18n("Flat and quiet: type, a small cover and plain controls.")
    ]
    readonly property var materialDescriptions: [
        i18n("Clear glass whose curved edge bends what is behind it, like macOS Tahoe. Shows as Frosted until Fluctus Glass is running."),
        i18n("Dense, softly blurred glass with a crisp outline, the look of macOS before Liquid Glass. Works without Fluctus Glass."),
        i18n("Your Plasma theme's widget background.")
    ]

    Kirigami.FormLayout {
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Look")
        }

        QQC2.ComboBox {
            id: lookCombo
            Kirigami.FormData.label: i18n("Look:")
            model: [i18n("Liquid"), i18n("Ambient"), i18n("Minimal")]
            onActivated: page.markCustom()
        }

        ConfigHint {
            text: page.lookDescriptions[Math.max(0, lookCombo.currentIndex)]
        }

        QQC2.CheckBox {
            id: tintCheck
            Kirigami.FormData.label: i18n("Color:")
            text: i18n("Tint with the cover's color")
            onToggled: page.markCustom()
        }

        ConfigHint {
            text: i18n("Picks the cover's most vivid color for the background wash, the progress bar and the play button. Off, they use your accent color.")
        }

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
                item.edited.connect(json => page.cfg_glassProfile = json);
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
            visible: materialCombo.currentIndex !== 2
            Kirigami.FormData.label: i18n("Corner roundness:")
            from: 0
            to: 36
            stepSize: 1
            format: function(v) { return i18n("%1 px", Math.round(v)); }
            onMoved: page.markCustom()
        }
    }
}
