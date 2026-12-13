// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Appearance page: desktop widget surface (Liquid Glass / Frosted / Plasma theme), glass profile,
// corner roundness, and panel display options. Follows docs/preferences-guidelines.md.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

KCM.SimpleKCM {
    id: page

    property alias cfg_surfaceMaterial: materialCombo.currentIndex
    property string cfg_glassProfile: '{"preset":"global"}'
    property alias cfg_cornerRadius: radiusSlider.value
    property alias cfg_heroSize: heroSizeSlider.value
    property alias cfg_heroWidth: heroWidthSlider.value
    property alias cfg_showBadgeInPanel: showBadgeCheck.checked
    property alias cfg_animateMascot: animateCheck.checked
    property alias cfg_shimmerWhileUpdating: shimmerCheck.checked
    property alias cfg_rippleOnComplete: rippleCheck.checked

    readonly property var materialDescriptions: [
        i18n("Clear glass whose curved edge bends your wallpaper behind the widget, matching Fluctus Battery and Dock."),
        i18n("Dense, softly blurred glass with a crisp outline. Works without Fluctus Glass."),
        i18n("Uses your current Plasma theme's standard widget background.")
    ]

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        PreviewLockBanner {}

        Kirigami.FormLayout {
            Layout.fillWidth: true
            enabled: !Plasmoid.previewMode
            opacity: enabled ? 1.0 : 0.45

            // -----------------------------------------------------------------
            Kirigami.Separator {
                Kirigami.FormData.isSection: true
                Kirigami.FormData.label: i18n("Widget Surface")
            }

            QQC2.ComboBox {
                id: materialCombo
                Kirigami.FormData.label: i18n("Material:")
                model: [
                    i18n("Liquid Glass"),
                    i18n("Frosted"),
                    i18n("Plasma theme")
                ]
            }

            ConfigHint {
                text: page.materialDescriptions[materialCombo.currentIndex] || ""
            }

            GlassEffectNotice {
                visible: materialCombo.currentIndex === 0 && Plasmoid.glassEffectState !== 2
                liquidChosen: materialCombo.currentIndex === 0
            }

            Loader {
                id: glassProfileLoader
                Kirigami.FormData.label: i18n("Glass style:")
                visible: materialCombo.currentIndex === 0 && Plasmoid.glassEffectState === 2
                active: visible
                source: "GlassProfileSettings.qml"
                onLoaded: {
                    item.profile = Qt.binding(() => page.cfg_glassProfile);
                    item.edited.connect(function(json) { page.cfg_glassProfile = json; });
                }
            }

            ConfigHint {
                visible: glassProfileLoader.visible
                text: i18n("Follows the global Fluctus Glass look unless customized for this widget.")
            }

            ConfigSlider {
                id: radiusSlider
                Kirigami.FormData.label: i18n("Corner roundness:")
                visible: materialCombo.currentIndex !== 2
                from: 8
                to: 36
                stepSize: 2
                format: function(v) { return i18n("%1 px", Math.round(v)); }
            }

            ConfigHint {
                visible: radiusSlider.visible
                text: i18n("Roundness of the desktop widget's outer corners.")
            }

            // -----------------------------------------------------------------
            Kirigami.Separator {
                Kirigami.FormData.isSection: true
                Kirigami.FormData.label: i18n("Mascot & Layout")
            }

            ConfigSlider {
                id: heroWidthSlider
                Kirigami.FormData.label: i18n("Mascot width:")
                from: 44
                to: 220
                stepSize: 4
                format: function(v) { return i18n("%1 px", Math.round(v)); }
            }

            ConfigSlider {
                id: heroSizeSlider
                Kirigami.FormData.label: i18n("Mascot height:")
                from: 44
                to: 180
                stepSize: 4
                format: function(v) { return i18n("%1 px", Math.round(v)); }
            }

            ConfigHint {
                text: i18n("Controls the width and height of the mascot hero area independently so square, wide, or tall sprites fit cleanly.")
            }

            QQC2.CheckBox {
                id: animateCheck
                Kirigami.FormData.label: i18n("Motion:")
                text: i18n("Bounce while updating or celebrating, and shiver when dramatic")
            }

            ConfigHint {
                text: i18n("Adds subtle idle motion on top of static SVG or PNG sprites. Animated GIF and WebP sprites still play either way.")
            }

            QQC2.CheckBox {
                id: shimmerCheck
                visible: materialCombo.currentIndex !== 2
                text: i18n("Orbit a specular shine around the glass outline while updating")
            }

            ConfigHint {
                visible: shimmerCheck.visible
                text: i18n("Uses the glass shader's rim light while a pacman transaction is running (0% idle CPU otherwise).")
            }

            QQC2.CheckBox {
                id: rippleCheck
                visible: materialCombo.currentIndex !== 2
                text: i18n("Play a refractive ripple across the glass when updates finish")
            }

            ConfigHint {
                visible: rippleCheck.visible
                text: i18n("Triggers a single optical refraction wave after an update completes (0% idle CPU otherwise).")
            }

            // -----------------------------------------------------------------
            Kirigami.Separator {
                Kirigami.FormData.isSection: true
                Kirigami.FormData.label: i18n("Panel Bar")
            }

            QQC2.CheckBox {
                id: showBadgeCheck
                Kirigami.FormData.label: i18n("Pending badge:")
                text: i18n("Show pending update count over the mascot in the panel")
            }

            ConfigHint {
                text: i18n("Turns red when critical security fixes or a large backlog are waiting.")
            }
        }
    }
}
