// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Behavior page: update app & arguments launcher, checked sources, check interval,
// emotional escalation thresholds, and backlog circuit breaker.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

KCM.SimpleKCM {
    id: page

    property alias cfg_updateExecutable: exeField.text
    property alias cfg_updateArgs: argsField.text
    property alias cfg_updateAppLabel: labelField.text
    property alias cfg_updateRunInTerminal: terminalCheck.checked
    property alias cfg_checkIntervalMinutes: intervalSlider.value
    property alias cfg_checkAur: aurCheck.checked
    property alias cfg_checkFlatpak: flatpakCheck.checked
    property alias cfg_checkSecurity: securityCheck.checked
    property alias cfg_curiousDays: curiousSlider.value
    property alias cfg_boredDays: boredSlider.value
    property alias cfg_sadDays: sadSlider.value
    property alias cfg_dramaticDays: dramaticSlider.value
    property alias cfg_circuitBreakerTotal: circuitBreakerSlider.value
    property alias cfg_celebrationHours: celebrationSlider.value
    property alias cfg_dramaticOnCriticalCve: criticalCveCheck.checked

    readonly property var detectedApps: Plasmoid.detectedUpdateApps || []
    readonly property string computedRunnerLabel: Plasmoid.runnerLabelForApp(
        exeField.text,
        argsField.text,
        labelField.text
    )

    function findMatchingPresetIndex() {
        for (let i = 0; i < detectedApps.length; ++i) {
            const p = detectedApps[i];
            if (p.executable === exeField.text
                && p.args === argsField.text
                && p.terminal === terminalCheck.checked) {
                return i;
            }
        }
        return detectedApps.length; // "Custom"
    }

    FileDialog {
        id: appBrowseDialog
        title: i18n("Choose Update Application")
        currentFolder: "file:///usr/bin"
        onAccepted: {
            const path = selectedFile.toString().replace(/^file:\/\//, "");
            if (path.length > 0) {
                exeField.text = path;
            }
        }
    }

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
                Kirigami.FormData.label: i18n("Update Launcher")
            }

            QQC2.ComboBox {
                id: presetCombo
                Kirigami.FormData.label: i18n("Quick preset:")
                visible: page.detectedApps.length > 0
                model: {
                    const names = [];
                    for (let i = 0; i < page.detectedApps.length; ++i) {
                        names.push(page.detectedApps[i].name);
                    }
                    names.push(i18n("Custom"));
                    return names;
                }
                currentIndex: page.findMatchingPresetIndex()
                onActivated: function(idx) {
                    if (idx >= 0 && idx < page.detectedApps.length) {
                        const p = page.detectedApps[idx];
                        exeField.text = p.executable;
                        argsField.text = p.args;
                        labelField.text = p.label;
                        terminalCheck.checked = p.terminal;
                    }
                }
            }

            ConfigHint {
                visible: presetCombo.visible
                text: {
                    const idx = presetCombo.currentIndex;
                    if (idx >= 0 && idx < page.detectedApps.length) {
                        return page.detectedApps[idx].description;
                    }
                    return i18n("Launches the custom application and arguments configured below.");
                }
            }

            RowLayout {
                Kirigami.FormData.label: i18n("Application:")
                Layout.fillWidth: true
                Layout.maximumWidth: Kirigami.Units.gridUnit * 22
                spacing: Kirigami.Units.smallSpacing

                QQC2.TextField {
                    id: exeField
                    Layout.fillWidth: true
                    placeholderText: "paru"
                }

                QQC2.Button {
                    text: i18n("Browse…")
                    icon.name: "document-open"
                    onClicked: appBrowseDialog.open()
                }
            }

            QQC2.TextField {
                id: argsField
                Kirigami.FormData.label: i18n("Arguments:")
                Layout.fillWidth: true
                Layout.maximumWidth: Kirigami.Units.gridUnit * 22
                placeholderText: i18n("Optional, e.g. -Syu && flatpak update or --mode update")
            }

            QQC2.TextField {
                id: labelField
                Kirigami.FormData.label: i18n("Button label:")
                Layout.fillWidth: true
                Layout.maximumWidth: Kirigami.Units.gridUnit * 22
                placeholderText: Plasmoid.runnerLabelForApp(exeField.text, argsField.text, "")
            }

            ConfigHint {
                text: i18n("The widget button will read “Update via %1”. Leave blank to derive automatically.", page.computedRunnerLabel)
            }

            QQC2.CheckBox {
                id: terminalCheck
                Kirigami.FormData.label: i18n("Terminal:")
                text: i18n("Run inside your default terminal and wait before closing")
            }

            ConfigHint {
                text: i18n("Turn off for graphical apps like CachyOS Package Installer or Discover; turn on for CLI tools like paru or pacman.")
            }

            // -----------------------------------------------------------------
            Kirigami.Separator {
                Kirigami.FormData.isSection: true
                Kirigami.FormData.label: i18n("Update Checks")
            }

            QQC2.CheckBox {
                id: aurCheck
                Kirigami.FormData.label: i18n("Check:")
                text: i18n("AUR packages via paru")
            }

            QQC2.CheckBox {
                id: flatpakCheck
                text: i18n("Flatpak apps (system and user installations)")
            }

            QQC2.CheckBox {
                id: securityCheck
                text: i18n("Arch Security Tracker CVEs (promotes patched libraries)")
            }

            ConfigSlider {
                id: intervalSlider
                Kirigami.FormData.label: i18n("Check every:")
                from: 15
                to: 720
                stepSize: 15
                format: function(v) {
                    const m = Math.round(v);
                    if (m < 60) {
                        return i18n("%1 min", m);
                    }
                    const h = Math.floor(m / 60);
                    const rem = m % 60;
                    return rem === 0 ? i18n("%1 h", h) : i18n("%1 h %2 m", h, rem);
                }
            }

            ConfigHint {
                text: i18n("Completed pacman and Flatpak updates are detected immediately via kernel and journal events without polling.")
            }

            // -----------------------------------------------------------------
            Kirigami.Separator {
                Kirigami.FormData.isSection: true
                Kirigami.FormData.label: i18n("Emotional Escalation")
            }

            ConfigSlider {
                id: curiousSlider
                Kirigami.FormData.label: i18n("Curious after:")
                from: 1
                to: 14
                stepSize: 1
                format: function(v) { return i18np("%1 day", "%1 days", Math.round(v)); }
                onMoved: {
                    if (boredSlider.value < value) boredSlider.value = value;
                    if (sadSlider.value < boredSlider.value) sadSlider.value = boredSlider.value;
                    if (dramaticSlider.value < sadSlider.value) dramaticSlider.value = sadSlider.value;
                }
            }

            ConfigSlider {
                id: boredSlider
                Kirigami.FormData.label: i18n("Bored after:")
                from: curiousSlider.value
                to: 30
                stepSize: 1
                format: function(v) { return i18np("%1 day", "%1 days", Math.round(v)); }
                onMoved: {
                    if (sadSlider.value < value) sadSlider.value = value;
                    if (dramaticSlider.value < sadSlider.value) dramaticSlider.value = sadSlider.value;
                }
            }

            ConfigSlider {
                id: sadSlider
                Kirigami.FormData.label: i18n("Sad after:")
                from: boredSlider.value
                to: 60
                stepSize: 1
                format: function(v) { return i18np("%1 day", "%1 days", Math.round(v)); }
                onMoved: {
                    if (dramaticSlider.value < value) dramaticSlider.value = value;
                }
            }

            ConfigSlider {
                id: dramaticSlider
                Kirigami.FormData.label: i18n("Dramatic after:")
                from: sadSlider.value
                to: 90
                stepSize: 1
                format: function(v) { return i18np("%1 day", "%1 days", Math.round(v)); }
            }

            ConfigSlider {
                id: celebrationSlider
                Kirigami.FormData.label: i18n("Celebrate for:")
                from: 0
                to: 24
                stepSize: 1
                format: function(v) {
                    const h = Math.round(v);
                    return h === 0 ? i18n("Off") : i18np("%1 hour", "%1 hours", h);
                }
            }

            ConfigHint {
                text: i18n("How long your companion stays in its celebrating mood right after you finish updating.")
            }

            // -----------------------------------------------------------------
            Kirigami.Separator {
                Kirigami.FormData.isSection: true
                Kirigami.FormData.label: i18n("Urgency & Backlog Limit")
            }

            QQC2.CheckBox {
                id: criticalCveCheck
                Kirigami.FormData.label: i18n("Critical CVEs:")
                text: i18n("Switch to dramatic immediately when a critical security fix waits")
            }

            ConfigSlider {
                id: circuitBreakerSlider
                Kirigami.FormData.label: i18n("Backlog limit:")
                from: 20
                to: 500
                stepSize: 10
                format: function(v) { return i18n("%1 pkgs", Math.round(v)); }
            }

            ConfigHint {
                text: i18n("At or above this many pending updates, the widget immediately escalates to dramatic backlog mode.")
            }
        }
    }
}
