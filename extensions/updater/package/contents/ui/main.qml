// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasmoid

PlasmoidItem {
    id: root

    readonly property bool isHorizontalPanel: Plasmoid.formFactor === PlasmaCore.Types.Horizontal
    readonly property bool isVerticalPanel: Plasmoid.formFactor === PlasmaCore.Types.Vertical
    readonly property bool inPanel: isHorizontalPanel || isVerticalPanel

    preferredRepresentation: inPanel ? compactRepresentation : fullRepresentation

    // On the desktop draw our own Liquid Glass or Frosted surface; with "Plasma theme"
    // Plasma's default card background is used instead.
    Plasmoid.backgroundHints: (!inPanel && Plasmoid.configuration.surfaceMaterial !== 2)
        ? PlasmaCore.Types.NoBackground
        : PlasmaCore.Types.DefaultBackground

    Plasmoid.icon: "system-software-update"

    toolTipMainText: {
        if (Plasmoid.isUpdatingNow) {
            return i18n("Fluctus Updater — Updating…");
        }
        if (Plasmoid.totalPendingCount === 0 && Plasmoid.rebootRequired) {
            return i18n("Fluctus Updater — Reboot waiting");
        }
        if (Plasmoid.totalPendingCount === 0) {
            return i18n("Fluctus Updater — %1", Plasmoid.moodLabel);
        }
        return i18np(
            "Fluctus Updater — %1 pending update",
            "Fluctus Updater — %1 pending updates",
            Plasmoid.totalPendingCount
        );
    }

    toolTipSubText: {
        const age = Plasmoid.lastUpdateText === "never"
            ? i18n("Never updated")
            : i18n("Updated %1", Plasmoid.lastUpdateText);
        if (Plasmoid.criticalCveCount > 0) {
            return i18np(
                "%1 critical CVE waiting · %2",
                "%1 critical CVEs waiting · %2",
                Plasmoid.criticalCveCount,
                age
            );
        }
        return Plasmoid.quip + "\n" + age;
    }

    function syncBackendConfig() {
        Plasmoid.syncConfig(
            Plasmoid.configuration.mascotPackId,
            Plasmoid.configuration.updateExecutable,
            Plasmoid.configuration.updateArgs,
            Plasmoid.configuration.updateAppLabel,
            Plasmoid.configuration.updateRunInTerminal,
            Plasmoid.configuration.checkIntervalMinutes,
            Plasmoid.configuration.checkAur,
            Plasmoid.configuration.checkFlatpak,
            Plasmoid.configuration.checkSecurity,
            Plasmoid.configuration.curiousDays,
            Plasmoid.configuration.boredDays,
            Plasmoid.configuration.sadDays,
            Plasmoid.configuration.dramaticDays,
            Plasmoid.configuration.circuitBreakerTotal,
            Plasmoid.configuration.celebrationHours,
            Plasmoid.configuration.dramaticOnCriticalCve
        );
    }

    Component.onCompleted: syncBackendConfig()

    Connections {
        target: Plasmoid.configuration
        function onMascotPackIdChanged() { root.syncBackendConfig(); }
        function onUpdateExecutableChanged() { root.syncBackendConfig(); }
        function onUpdateArgsChanged() { root.syncBackendConfig(); }
        function onUpdateAppLabelChanged() { root.syncBackendConfig(); }
        function onUpdateRunInTerminalChanged() { root.syncBackendConfig(); }
        function onCheckIntervalMinutesChanged() { root.syncBackendConfig(); }
        function onCheckAurChanged() { root.syncBackendConfig(); }
        function onCheckFlatpakChanged() { root.syncBackendConfig(); }
        function onCheckSecurityChanged() { root.syncBackendConfig(); }
        function onCuriousDaysChanged() { root.syncBackendConfig(); }
        function onBoredDaysChanged() { root.syncBackendConfig(); }
        function onSadDaysChanged() { root.syncBackendConfig(); }
        function onDramaticDaysChanged() { root.syncBackendConfig(); }
        function onCircuitBreakerTotalChanged() { root.syncBackendConfig(); }
        function onCelebrationHoursChanged() { root.syncBackendConfig(); }
        function onDramaticOnCriticalCveChanged() { root.syncBackendConfig(); }
    }

    compactRepresentation: CompactView {
        isVertical: root.isVerticalPanel
        toggleExpanded: function() {
            root.expanded = !root.expanded;
        }
    }

    fullRepresentation: FullView {
        inPanel: root.inPanel
    }
}
