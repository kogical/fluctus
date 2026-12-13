// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Adaptive full widget body (desktop Liquid Glass / Frosted card or panel popup):
//   - Compact tile (small desktop widget with NO updates list): centered mascot + headline + CTA
//   - Wide landscape desktop widget: balanced two-column split (~35% hero left, ~65% list right)
//   - Standard vertical / narrow / panel popup: header, mascot hero (independent width & height),
//     always-scrollable updates list whenever updates exist, and repurposed Update/Restart CTA.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid

import "Style.js" as Style

Item {
    id: fullView

    required property bool inPanel

    readonly property bool dark: Style.isDark(Kirigami.Theme.textColor)
    readonly property bool showRebootState: Plasmoid.rebootRequired
        && !Plasmoid.isUpdatingNow
        && Plasmoid.totalPendingCount === 0
    readonly property color rebootAccent: Style.rebootColor(dark, Plasmoid.packColors)
    readonly property color statusAccent: Style.statusColor(
        Plasmoid.mood,
        Plasmoid.criticalCveCount,
        Plasmoid.highCveCount,
        Plasmoid.circuitBreakerTripped,
        dark,
        showRebootState,
        Plasmoid.packColors
    )
    readonly property color shimmerAccent: Style.packColor(Plasmoid.packColors, "shimmer", "#64d2ff")
    readonly property color rippleAccent: Style.packColor(Plasmoid.packColors, "ripple", "#4cd964")

    function packLabel(key, fallback) {
        const labels = Plasmoid.packLabels;
        if (labels && labels[key] && String(labels[key]).length > 0) {
            return String(labels[key]);
        }
        return fallback;
    }

    readonly property real baseFont: Kirigami.Theme.defaultFont.pixelSize
    readonly property real padding: inPanel
        ? Kirigami.Units.largeSpacing * 1.5
        : Math.round(Math.max(Kirigami.Units.largeSpacing * 1.15, Math.min(width, height) * 0.055))

    readonly property real configuredHeroWidth: Math.max(44, Math.min(220, Plasmoid.configuration.heroWidth || 64))
    readonly property real configuredHeroHeight: Math.max(44, Math.min(180, Plasmoid.configuration.heroSize || 64))

    readonly property bool hasUpdatesList: Plasmoid.updatesModel.count > 0 || Plasmoid.totalPendingCount > 0
    readonly property bool wideLayout: !inPanel
        && width >= Kirigami.Units.gridUnit * 22
        && width > height * 1.3
        && hasUpdatesList
    // Only use the list-less centered tile when there are no pending updates to scroll through
    readonly property bool compactTile: !inPanel
        && !wideLayout
        && !hasUpdatesList
        && (width < Kirigami.Units.gridUnit * 16 || height < Kirigami.Units.gridUnit * 14)
    readonly property bool narrowVertical: !inPanel && !wideLayout && !compactTile && width < Kirigami.Units.gridUnit * 17

    readonly property string ageText: Plasmoid.lastUpdateText === "never"
        ? i18n("Never updated")
        : i18n("Updated %1", Plasmoid.lastUpdateText)

    readonly property string widgetTitleText: packLabel("title", i18n("Updates"))

    readonly property string ctaText: {
        if (showRebootState) {
            return packLabel("rebootButton", i18n("Restart System"));
        }
        const tpl = packLabel("updateButton", "");
        if (tpl.length > 0) {
            return tpl.indexOf("%1") >= 0 ? tpl.replace("%1", Plasmoid.updateRunnerLabel) : tpl;
        }
        return i18n("Update via %1", Plasmoid.updateRunnerLabel);
    }

    property int updatingFrameIndex: 0

    Timer {
        interval: 450
        repeat: true
        running: Plasmoid.isUpdatingNow && fullView.visible
        onTriggered: fullView.updatingFrameIndex = (fullView.updatingFrameIndex + 1) % 60
        onRunningChanged: {
            if (running) {
                fullView.updatingFrameIndex = 0;
            }
        }
    }

    readonly property string headlineText: {
        if (Plasmoid.isUpdatingNow) {
            const frames = Plasmoid.updatingHeadlineFrames;
            if (frames && frames.length > 0) {
                return frames[fullView.updatingFrameIndex % frames.length];
            }
            const dots = ".".repeat((fullView.updatingFrameIndex % 3) + 1);
            return i18n("Updating system%1", dots);
        }
        if (showRebootState) {
            return Plasmoid.customHeadline.length > 0 ? Plasmoid.customHeadline : i18n("Reboot waiting");
        }
        if (Plasmoid.customHeadline.length > 0 && !Plasmoid.circuitBreakerTripped) {
            return Plasmoid.customHeadline;
        }
        if (Plasmoid.totalPendingCount === 0) {
            return Plasmoid.mood === 1 ? i18n("Freshly updated") : i18n("All caught up");
        }
        if (Plasmoid.criticalCveCount > 0) {
            return i18np(
                "%1 update · %2 critical CVE",
                "%1 updates · %2 critical CVEs",
                Plasmoid.totalPendingCount,
                Plasmoid.criticalCveCount
            );
        }
        return i18np(
            "%1 update waiting",
            "%1 updates waiting",
            Plasmoid.totalPendingCount
        );
    }

    readonly property color headlineColor: {
        if (Plasmoid.isUpdatingNow) {
            return Kirigami.Theme.textColor;
        }
        if (showRebootState) {
            return rebootAccent;
        }
        if (Plasmoid.criticalCveCount > 0 || Plasmoid.circuitBreakerTripped) {
            return statusAccent;
        }
        return Kirigami.Theme.textColor;
    }

    readonly property string subMetaText: {
        const parts = [];
        if (showRebootState && Plasmoid.rebootSummary.length > 0) {
            parts.push(Plasmoid.rebootSummary);
        }
        parts.push(ageText);
        if (Plasmoid.pacmanPendingCount > 0) {
            parts.push(i18n("Pacman %1", Plasmoid.pacmanPendingCount));
        }
        if (Plasmoid.aurPendingCount > 0) {
            parts.push(i18n("AUR %1", Plasmoid.aurPendingCount));
        }
        if (Plasmoid.flatpakPendingCount > 0) {
            parts.push(i18n("Flatpak %1", Plasmoid.flatpakPendingCount));
        }
        if (Plasmoid.rebootRequired && Plasmoid.totalPendingCount > 0 && !Plasmoid.isUpdatingNow) {
            parts.push(i18n("Reboot waiting"));
        }
        return parts.join("  ·  ");
    }

    readonly property real popupWidth: Kirigami.Units.gridUnit * 21
    readonly property real naturalBodyHeight: {
        const heroH = Math.max(configuredHeroHeight, Kirigami.Units.gridUnit * 3.8);
        const headerH = Kirigami.Units.gridUnit * 1.8 + heroH + Kirigami.Units.largeSpacing * 2;
        const listH = Plasmoid.updatesModel.count > 0
            ? Math.min(Kirigami.Units.gridUnit * 13, Math.max(Kirigami.Units.gridUnit * 4, Plasmoid.updatesModel.count * Kirigami.Units.gridUnit * 2.8))
            : (Plasmoid.totalPendingCount > 0 ? Kirigami.Units.gridUnit * 2.5 : 0);
        const footerH = ((Plasmoid.totalPendingCount > 0 || showRebootState) && !Plasmoid.isUpdatingNow)
            ? Kirigami.Units.gridUnit * 2.6
            : 0;
        return headerH + listH + footerH + padding * 2;
    }

    Layout.minimumWidth: inPanel ? popupWidth : Kirigami.Units.gridUnit * 9
    Layout.minimumHeight: inPanel ? Kirigami.Units.gridUnit * 10 : Kirigami.Units.gridUnit * 8
    Layout.preferredWidth: inPanel ? popupWidth : Kirigami.Units.gridUnit * 20
    Layout.preferredHeight: inPanel
        ? Math.min(Kirigami.Units.gridUnit * 29, Math.max(Kirigami.Units.gridUnit * 10.5, naturalBodyHeight))
        : Kirigami.Units.gridUnit * 16

    property point lastPointer: Qt.point(width / 2, height / 2)

    // Passive ancestor HoverHandler (same pattern as Fluctus Dock): never blocks child buttons,
    // rows, or scrollbars, while keeping Liquid Glass mouse backlight active across the widget.
    HoverHandler {
        id: glassPointerHover
        blocking: false
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
        onPointChanged: {
            if (hovered) {
                fullView.lastPointer = point.position;
            }
        }
    }

    WidgetSurface {
        id: surface
        anchors.fill: parent
        material: Plasmoid.configuration.surfaceMaterial
        glassProfile: Plasmoid.configuration.glassProfile
        radius: Plasmoid.configuration.cornerRadius
        windowType: fullView.inPanel ? "popup" : "desktop"
        externalPointer: true
        pointerPos: fullView.lastPointer
        pointerHovered: glassPointerHover.hovered
        shimmerActive: Plasmoid.isUpdatingNow && Plasmoid.configuration.shimmerWhileUpdating
        shimmerColor: fullView.shimmerAccent
        rippleColor: fullView.rippleAccent
    }

    Connections {
        target: Plasmoid
        function onUpdateCompletedRipple() {
            if (Plasmoid.previewMode || Plasmoid.configuration.rippleOnComplete) {
                surface.triggerRipple();
            }
        }
    }

    // Reusable spinning refresh icon button (no separate spinner widget)
    component RefreshButton: Item {
        id: btn
        implicitWidth: Math.round(fullView.baseFont * 2.0)
        implicitHeight: implicitWidth

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: Style.alpha(Kirigami.Theme.textColor, refreshHover.hovered && !Plasmoid.previewMode ? 0.18 : 0)
            border.width: refreshHover.hovered && !Plasmoid.previewMode ? 1 : 0
            border.color: Style.alpha(Kirigami.Theme.textColor, 0.22)
            Behavior on color { ColorAnimation { duration: 110 } }
        }

        Kirigami.Icon {
            id: refreshIcon
            anchors.centerIn: parent
            width: Math.round(fullView.baseFont * 1.15)
            height: width
            source: "view-refresh-symbolic"
            isMask: true
            color: Kirigami.Theme.textColor
            opacity: Plasmoid.isChecking ? 1.0 : (refreshHover.hovered ? 1.0 : 0.58)
            transformOrigin: Item.Center

            RotationAnimation on rotation {
                from: 0
                to: 360
                duration: 900
                loops: Animation.Infinite
                running: Plasmoid.isChecking
                onStopped: refreshIcon.rotation = 0
            }
        }

        HoverHandler {
            id: refreshHover
            cursorShape: !Plasmoid.isChecking && !Plasmoid.previewMode ? Qt.PointingHandCursor : Qt.ArrowCursor
        }
        TapHandler {
            enabled: !Plasmoid.isChecking && !Plasmoid.previewMode
            onTapped: Plasmoid.checkNow()
        }

        QQC2.ToolTip.visible: refreshHover.hovered
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
        QQC2.ToolTip.text: Plasmoid.isChecking ? i18n("Checking for updates…") : i18n("Check for updates")
    }

    // Reusable preview-exit pill (shown ONLY while Settings -> Preview mode is active)
    component PreviewExitChip: Rectangle {
        visible: Plasmoid.previewMode
        radius: height / 2
        color: Style.alpha(Kirigami.Theme.textColor, previewExitHover.hovered ? 0.22 : 0.13)
        border.width: 1
        border.color: Style.alpha(Kirigami.Theme.textColor, previewExitHover.hovered ? 0.34 : 0.2)
        implicitWidth: previewExitLabel.implicitWidth + 14
        implicitHeight: previewExitLabel.implicitHeight + 6
        Behavior on color { ColorAnimation { duration: 110 } }

        QQC2.Label {
            id: previewExitLabel
            anchors.centerIn: parent
            text: i18n("Preview · Exit")
            color: Kirigami.Theme.textColor
            font.pixelSize: Math.max(10, Math.round(fullView.baseFont * 0.78))
            font.weight: Font.DemiBold
        }

        HoverHandler {
            id: previewExitHover
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler { onTapped: Plasmoid.previewMode = false }
    }

    // Reusable CTA button:
    //   - Hidden when up to date and no reboot is waiting
    //   - Shows "Update via <runner>" when updates are pending
    //   - Repurposed into yellow "Restart System" (Plasma abortable confirmation dialog) when reboot is waiting
    component UpdateCtaButton: Rectangle {
        id: ctaBtn
        property bool expandWidth: true
        readonly property color ctaAccent: fullView.showRebootState ? fullView.rebootAccent : fullView.statusAccent
        visible: (Plasmoid.totalPendingCount > 0 || fullView.showRebootState) && !Plasmoid.isUpdatingNow
        Layout.fillWidth: expandWidth
        Layout.alignment: expandWidth ? Qt.AlignVCenter : Qt.AlignRight
        Layout.maximumWidth: parent ? parent.width : Kirigami.Units.gridUnit * 20
        radius: height / 2
        implicitWidth: ctaRow.implicitWidth + 24
        implicitHeight: ctaRow.implicitHeight + 12
        color: Style.alpha(ctaAccent, ctaHover.hovered ? 0.34 : 0.18)
        border.width: 1
        border.color: Style.alpha(ctaAccent, ctaHover.hovered ? 0.64 : 0.36)
        Behavior on color { ColorAnimation { duration: 120 } }
        Behavior on border.color { ColorAnimation { duration: 120 } }

        RowLayout {
            id: ctaRow
            anchors.centerIn: parent
            spacing: 7

            Kirigami.Icon {
                implicitWidth: Math.round(fullView.baseFont * 1.05)
                implicitHeight: implicitWidth
                source: fullView.showRebootState ? "system-reboot-symbolic" : "download-symbolic"
                isMask: true
                color: ctaBtn.ctaAccent
            }

            QQC2.Label {
                text: fullView.ctaText
                font.pixelSize: Math.round(fullView.baseFont * 0.92)
                font.weight: Font.DemiBold
                color: ctaBtn.ctaAccent
                elide: Text.ElideRight
                Layout.maximumWidth: Math.max(72, ctaBtn.width - 38)
            }
        }

        HoverHandler {
            id: ctaHover
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            onTapped: {
                if (fullView.showRebootState) {
                    Plasmoid.requestReboot();
                } else {
                    Plasmoid.launchUpdate();
                }
            }
        }
    }

    // Reusable scrollable updates list
    component ScrollableUpdatesList: QQC2.ScrollView {
        clip: true
        QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff
        QQC2.ScrollBar.vertical.policy: QQC2.ScrollBar.AsNeeded

        ListView {
            id: innerList
            clip: true
            interactive: true
            boundsBehavior: Flickable.StopAtBounds
            model: Plasmoid.updatesModel

            delegate: UpdateRow {
                width: ListView.view.width - (ListView.view.contentHeight > ListView.view.height ? 12 : 0)
                fontSize: fullView.baseFont
                packLabels: Plasmoid.packLabels
                showSeparator: index < ListView.view.count - 1
            }

            footer: Item {
                width: ListView.view ? ListView.view.width : 0
                height: Plasmoid.hiddenLibraryCount > 0
                    ? Math.round(fullView.baseFont * 1.6) + Kirigami.Units.mediumSpacing
                    : 0
                visible: Plasmoid.hiddenLibraryCount > 0

                QQC2.Label {
                    anchors.fill: parent
                    verticalAlignment: Text.AlignVCenter
                    opacity: 0.52
                    elide: Text.ElideRight
                    font.pixelSize: Math.max(10, Math.round(fullView.baseFont * 0.82))
                    text: i18np(
                        "+ %1 library or rebuild update omitted",
                        "+ %1 library and rebuild updates omitted",
                        Plasmoid.hiddenLibraryCount
                    )
                }
            }
        }
    }

    // =========================================================================
    // 1. Compact desktop tile (ONLY when 0 pending updates — e.g. All caught up / Reboot waiting)
    // =========================================================================
    ColumnLayout {
        visible: fullView.compactTile
        anchors.fill: parent
        anchors.margins: fullView.padding
        spacing: Kirigami.Units.smallSpacing

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            QQC2.Label {
                Layout.fillWidth: true
                text: Plasmoid.activePackName
                font.pixelSize: Math.round(fullView.baseFont * 0.92)
                font.weight: Font.Medium
                opacity: 0.68
                elide: Text.ElideRight
            }

            RefreshButton {}
            PreviewExitChip {}
        }

        Item { Layout.fillHeight: true }

        MascotView {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.max(
                40,
                Math.min(fullView.configuredHeroWidth, fullView.width * 0.62)
            )
            Layout.preferredHeight: Math.max(
                40,
                Math.min(fullView.configuredHeroHeight, fullView.height * 0.42)
            )
            sourceUrl: Plasmoid.activeSpriteUrl
            animatedSource: Plasmoid.activeSpriteAnimated
            pixelArt: Plasmoid.activeSpritePixelArt
            animateMotion: Plasmoid.configuration.animateMascot
            moodKey: Plasmoid.moodKey
        }

        QQC2.Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: fullView.headlineText
            font.pixelSize: Math.round(fullView.baseFont * 1.1)
            font.weight: Font.DemiBold
            color: fullView.headlineColor
            elide: Text.ElideRight
        }

        QQC2.Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: fullView.showRebootState ? fullView.subMetaText : Plasmoid.quip
            font.pixelSize: Math.max(10, Math.round(fullView.baseFont * 0.85))
            opacity: 0.65
            elide: Text.ElideRight
            maximumLineCount: 2
            wrapMode: Text.WordWrap
        }

        Item { Layout.fillHeight: true }

        UpdateCtaButton {
            expandWidth: true
        }
    }

    // =========================================================================
    // 2. Wide landscape desktop widget (balanced two-column split: ~34% hero, ~66% scrollable list)
    // =========================================================================
    RowLayout {
        visible: fullView.wideLayout
        anchors.fill: parent
        anchors.margins: fullView.padding
        spacing: Kirigami.Units.largeSpacing * 1.25

        // Left column: compact mascot hero + status + CTA (strictly capped so the list breathes)
        ColumnLayout {
            readonly property real colWidth: Math.round(
                Math.min(
                    Math.max(Kirigami.Units.gridUnit * 14, fullView.configuredHeroWidth + Kirigami.Units.gridUnit * 5),
                    fullView.width * 0.36
                )
            )
            Layout.fillWidth: false
            Layout.minimumWidth: Math.min(Kirigami.Units.gridUnit * 10.5, fullView.width * 0.36)
            Layout.preferredWidth: colWidth
            Layout.maximumWidth: colWidth
            Layout.fillHeight: true
            spacing: Kirigami.Units.smallSpacing

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                QQC2.Label {
                    Layout.fillWidth: true
                    text: fullView.widgetTitleText
                    font.pixelSize: Math.round(fullView.baseFont * 1.2)
                    font.weight: Font.DemiBold
                    color: Kirigami.Theme.textColor
                    elide: Text.ElideRight
                }
            }

            Item { Layout.fillHeight: true }

            MascotView {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: Math.max(
                    44,
                    Math.min(fullView.configuredHeroWidth, parent.colWidth - Kirigami.Units.largeSpacing)
                )
                Layout.preferredHeight: Math.max(
                    44,
                    Math.min(fullView.configuredHeroHeight, fullView.height * 0.42)
                )
                sourceUrl: Plasmoid.activeSpriteUrl
                animatedSource: Plasmoid.activeSpriteAnimated
                pixelArt: Plasmoid.activeSpritePixelArt
                animateMotion: Plasmoid.configuration.animateMascot
                moodKey: Plasmoid.moodKey
            }

            QQC2.Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: fullView.headlineText
                font.pixelSize: Math.round(fullView.baseFont * 1.04)
                font.weight: Font.DemiBold
                color: fullView.headlineColor
                elide: Text.ElideRight
            }

            QQC2.Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: Plasmoid.circuitBreakerTripped ? Plasmoid.circuitBreakerMessage : Plasmoid.quip
                font.pixelSize: Math.round(fullView.baseFont * 0.86)
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                opacity: 0.72
            }

            QQC2.Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: fullView.subMetaText
                font.pixelSize: Math.max(10, Math.round(fullView.baseFont * 0.78))
                font.features: { "tnum": 1 }
                elide: Text.ElideRight
                opacity: 0.52
            }

            Item { Layout.fillHeight: true }

            UpdateCtaButton {
                expandWidth: true
            }
        }

        // Right column: Refresh + Preview chip + generous scrollable updates list
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Kirigami.Units.smallSpacing

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                QQC2.Label {
                    Layout.fillWidth: true
                    text: Plasmoid.updatesModel.count > 0
                        ? i18np("%1 notable", "%1 notable", Plasmoid.updatesModel.count)
                        : i18n("Background updates")
                    font.pixelSize: Math.round(fullView.baseFont * 0.88)
                    font.weight: Font.Medium
                    opacity: 0.58
                    elide: Text.ElideRight
                }

                RefreshButton {}
                PreviewExitChip {}
            }

            ScrollableUpdatesList {
                visible: Plasmoid.updatesModel.count > 0
                Layout.fillWidth: true
                Layout.fillHeight: true
            }

            QQC2.Label {
                visible: Plasmoid.updatesModel.count === 0 && Plasmoid.totalPendingCount > 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.WordWrap
                opacity: 0.62
                font.pixelSize: Math.round(fullView.baseFont * 0.88)
                text: i18np(
                    "%1 background library or rebuild update pending.",
                    "%1 background library and rebuild updates pending.",
                    Plasmoid.totalPendingCount
                )
            }
        }
    }

    // =========================================================================
    // 3. Standard vertical / narrow desktop widget & panel popup (ALWAYS scrollable list)
    // =========================================================================
    ColumnLayout {
        visible: !fullView.compactTile && !fullView.wideLayout
        anchors.fill: parent
        anchors.margins: fullView.padding
        spacing: fullView.narrowVertical ? Kirigami.Units.smallSpacing : Kirigami.Units.mediumSpacing

        // Clean header: title on the left, refresh button + preview-exit chip in the top-right
        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            QQC2.Label {
                Layout.fillWidth: true
                text: fullView.widgetTitleText
                font.pixelSize: Math.round(fullView.baseFont * (fullView.narrowVertical ? 1.12 : 1.24))
                font.weight: Font.DemiBold
                color: Kirigami.Theme.textColor
                elide: Text.ElideRight
            }

            RefreshButton {}
            PreviewExitChip {}
        }

        // Mascot hero band — width & height scale cleanly with Appearance -> Mascot width / height
        RowLayout {
            Layout.fillWidth: true
            Layout.minimumHeight: Math.min(
                fullView.configuredHeroHeight,
                Math.max(44, fullView.height * (fullView.hasUpdatesList ? 0.28 : 0.42))
            )
            spacing: fullView.narrowVertical ? Kirigami.Units.mediumSpacing : Kirigami.Units.largeSpacing

            MascotView {
                readonly property real maxW: fullView.narrowVertical
                    ? fullView.width * 0.28
                    : fullView.width * 0.42
                readonly property real maxH: Math.max(
                    44,
                    fullView.height * (fullView.hasUpdatesList ? 0.28 : 0.44)
                )
                Layout.preferredWidth: Math.max(38, Math.min(fullView.configuredHeroWidth, maxW))
                Layout.preferredHeight: Math.max(38, Math.min(fullView.configuredHeroHeight, maxH))
                Layout.alignment: Qt.AlignVCenter
                sourceUrl: Plasmoid.activeSpriteUrl
                animatedSource: Plasmoid.activeSpriteAnimated
                pixelArt: Plasmoid.activeSpritePixelArt
                animateMotion: Plasmoid.configuration.animateMascot
                moodKey: Plasmoid.moodKey
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                spacing: 2

                QQC2.Label {
                    Layout.fillWidth: true
                    text: fullView.headlineText
                    font.pixelSize: Math.round(fullView.baseFont * (fullView.narrowVertical ? 1.0 : 1.08))
                    font.weight: Font.DemiBold
                    color: fullView.headlineColor
                    elide: Text.ElideRight
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    text: Plasmoid.circuitBreakerTripped
                        ? Plasmoid.circuitBreakerMessage
                        : Plasmoid.quip
                    font.pixelSize: Math.round(fullView.baseFont * (fullView.narrowVertical ? 0.84 : 0.92))
                    wrapMode: Text.WordWrap
                    maximumLineCount: fullView.narrowVertical ? 2 : 3
                    elide: Text.ElideRight
                    color: Kirigami.Theme.textColor
                    opacity: 0.74
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    text: fullView.subMetaText
                    font.pixelSize: Math.max(10, Math.round(fullView.baseFont * 0.78))
                    font.features: { "tnum": 1 }
                    elide: Text.ElideRight
                    color: Kirigami.Theme.textColor
                    opacity: 0.52
                }
            }
        }

        ScrollableUpdatesList {
            visible: Plasmoid.updatesModel.count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: Kirigami.Units.gridUnit * 2.5
        }

        QQC2.Label {
            visible: Plasmoid.updatesModel.count === 0 && Plasmoid.totalPendingCount > 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            opacity: 0.62
            font.pixelSize: Math.round(fullView.baseFont * 0.88)
            text: i18np(
                "%1 background library or rebuild update pending.",
                "%1 background library and rebuild updates pending.",
                Plasmoid.totalPendingCount
            )
        }

        Item {
            visible: Plasmoid.updatesModel.count === 0 && !fullView.inPanel
            Layout.fillHeight: true
        }

        UpdateCtaButton {}
    }
}
