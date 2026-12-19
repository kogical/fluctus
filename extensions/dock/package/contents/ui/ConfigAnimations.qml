// SPDX-FileCopyrightText: 2026 Fluctus Contributors
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

KCM.SimpleKCM {
    id: page

    property alias cfg_useSystemAnimationSettings: useSystemCheck.checked
    property alias cfg_reducedMotion: reducedMotionCheck.checked
    property alias cfg_animationSpeed: speedSlider.value
    property alias cfg_bounceEnabled: bounceCheck.checked
    property alias cfg_bounceRatio: bounceSlider.value
    property alias cfg_groupPopupShowDelayMs: popupShowSlider.value
    property alias cfg_groupPopupHideDelayMs: popupHideSlider.value
    property alias cfg_popupSlideDurationMs: popupSlideSlider.value
    property alias cfg_popupMorphEnabled: popupMorphCheck.checked
    property alias cfg_popupMorphDurationMs: popupMorphSlider.value

    readonly property bool systemReducedMotion: Boolean(Plasmoid && Plasmoid.systemReducedMotion)
    readonly property real systemAnimationSpeed: (Plasmoid && Plasmoid.systemAnimationSpeed > 0)
        ? Plasmoid.systemAnimationSpeed
        : 1.0
    readonly property bool effectiveReducedMotion: useSystemCheck.checked
        ? systemReducedMotion
        : reducedMotionCheck.checked

    function formatSpeed(v) {
        const rounded = Math.round(v * 100) / 100;
        const text = (rounded % 1 === 0) ? rounded.toFixed(1) : String(rounded);
        return i18n("%1×", text);
    }

    Kirigami.FormLayout {
        // ---------------------------------------------------------------------
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Motion")
        }

        QQC2.CheckBox {
            id: useSystemCheck
            Kirigami.FormData.label: i18n("System settings:")
            text: i18n("Use system animation settings")
        }

        ConfigHint {
            text: page.systemReducedMotion
                ? i18n("System animations are currently turned off (reduced motion). Uncheck to override for the dock.")
                : i18n("System animation speed is currently %1. Uncheck to override for the dock.", page.formatSpeed(page.systemAnimationSpeed))
        }

        QQC2.CheckBox {
            id: reducedMotionCheck
            enabled: !useSystemCheck.checked
            Kirigami.FormData.label: i18n("Reduced motion:")
            text: i18n("Turn off dock animations and transitions")
        }

        ConfigHint {
            text: i18n("Turns off icon magnification, bouncing, glass pointer lighting, and dock transitions.")
        }

        ConfigSlider {
            id: speedSlider
            enabled: !useSystemCheck.checked && !reducedMotionCheck.checked
            Kirigami.FormData.label: i18n("Animation speed:")
            from: 0.25
            to: 3.0
            stepSize: 0.25
            format: function(v) { return page.formatSpeed(v); }
        }

        ConfigHint {
            text: i18n("Higher values make dock springs, transitions, and icon bounces finish faster.")
        }

        // ---------------------------------------------------------------------
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Bounce")
        }

        QQC2.CheckBox {
            id: bounceCheck
            enabled: !page.effectiveReducedMotion
            Kirigami.FormData.label: i18n("Bounce:")
            text: i18n("Bounce icons while apps open or need attention")
        }

        ConfigSlider {
            id: bounceSlider
            enabled: !page.effectiveReducedMotion && bounceCheck.checked
            Kirigami.FormData.label: i18n("Bounce height:")
            from: 0.2
            to: 0.9
            stepSize: 0.05
        }

        ConfigHint {
            text: page.effectiveReducedMotion
                ? i18n("Icon bouncing is turned off while reduced motion is active.")
                : i18n("Measured as a share of the icon size. If the panel is too short, bounces are lowered automatically instead of being cut off. Size & Spacing shows a panel height with room for the full bounce.")
        }

        // ---------------------------------------------------------------------
        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Window Previews")
        }

        ConfigSlider {
            id: popupShowSlider
            Kirigami.FormData.label: i18n("Popup show delay:")
            from: 0
            to: 800
            stepSize: 25
            format: function(v) {
                const ms = Math.round(v);
                return ms <= 0 ? i18n("Instant") : i18n("%1 ms", ms);
            }
        }

        ConfigHint {
            text: i18n("How long the pointer rests on an icon before its tooltip or window preview opens.")
        }

        ConfigSlider {
            id: popupHideSlider
            Kirigami.FormData.label: i18n("Popup hide delay:")
            from: 100
            to: 1000
            stepSize: 20
            format: function(v) { return i18n("%1 ms", Math.round(v)); }
        }

        ConfigHint {
            text: i18n("How long a grouped window preview stays open after the pointer leaves both the icon and the preview.")
        }

        ConfigSlider {
            id: popupSlideSlider
            enabled: !page.effectiveReducedMotion
            Kirigami.FormData.label: i18n("Slide-in duration:")
            from: 0
            to: 600
            stepSize: 20
            format: function(v) {
                const ms = Math.round(v);
                return ms <= 0 ? i18n("Instant") : i18n("%1 ms", ms);
            }
        }

        ConfigHint {
            text: page.effectiveReducedMotion
                ? i18n("Popup slide-in animations are turned off while reduced motion is active.")
                : i18n("How long tooltips and window previews take to slide in when hovering an icon. Set to Instant to open without sliding.")
        }

        QQC2.CheckBox {
            id: popupMorphCheck
            enabled: !page.effectiveReducedMotion
            Kirigami.FormData.label: i18n("Size morphing:")
            text: i18n("Smoothly morph hover popups when content size changes")
        }

        ConfigSlider {
            id: popupMorphSlider
            enabled: !page.effectiveReducedMotion && popupMorphCheck.checked
            Kirigami.FormData.label: i18n("Morph duration:")
            from: 60
            to: 600
            stepSize: 20
            format: function(v) { return i18n("%1 ms", Math.round(v)); }
        }

        ConfigHint {
            text: page.effectiveReducedMotion
                ? i18n("Popup size morphing is turned off while reduced motion is active.")
                : i18n("Animates the popup frame smoothly when moving between icons or when previews, progress bars, or media controls appear.")
        }
    }
}
