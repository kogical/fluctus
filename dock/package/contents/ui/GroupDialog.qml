// SPDX-FileCopyrightText: 2026 Fluctus Contributors
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.components as PlasmaComponents3
import org.kde.plasma.plasmoid
import org.kde.pipewire as PipeWire
import org.kde.taskmanager as TaskManager

// Unified hover + click window selector for grouped applications (childCount > 1).
// Uses PlasmaCore.Dialog with WindowType.Tooltip so KWin's HighlightWindow effect keeps
// the popup visible while hovering preview cards, and promotes hover -> click-pinned in-place
// without flashing or changing geometry.
PlasmaCore.Dialog {
    id: groupDialog

    // ── Tunable timing constants (driven from main.qml via Preferences → Animations) ──
    /// Delay (ms) before opening when hovering a grouped dock icon.
    property int hoverOpenDelayMs: 250
    /// Grace delay (ms) before closing after pointer leaves both icon and popup.
    property int leaveDismissMs: 280
    /// Duration (ms) of the popup slide-in entrance animation (0 = instant).
    property int slideDurationMs: 160

    property var rootRef
    property var tasksModelRef
    property real durationFactor: 1.0
    property var ownerDelegate: null
    property var pendingHoverDelegate: null
    property string groupTitle: ""
    property var groupIcon
    property int groupCount: 0

    property int parentRow: -1
    property string highlightedWinId: ""
    property bool pinned: false
    property bool suppressDeactivateClose: false
    readonly property bool ownerHovered: Boolean(ownerDelegate && ownerDelegate.containsPointer)
    readonly property bool inPopupBridge: Boolean(rootRef && rootRef.pointerInPopupBridge)
    readonly property bool popupHovered: Boolean(Plasmoid && Plasmoid.popupWindowHovered)
    readonly property bool useLiquidGlass: Boolean(rootRef && rootRef.popupLiquidGlassEnabled)
    readonly property bool ownerBusy: Boolean(ownerDelegate && (ownerDelegate.smartProgressVisible || ownerDelegate.isStartup))
    property bool _wasOwnerProgressVisible: false

    onOwnerDelegateChanged: {
        _wasOwnerProgressVisible = Boolean(ownerDelegate && ownerDelegate.smartProgressVisible);
    }

    readonly property Connections _ownerBusyConnections: Connections {
        target: groupDialog.ownerDelegate
        ignoreUnknownSignals: true
        function onSmartProgressVisibleChanged() {
            const nowBusy = Boolean(groupDialog.ownerDelegate && groupDialog.ownerDelegate.smartProgressVisible);
            if (groupDialog.visible && groupDialog._wasOwnerProgressVisible && !nowBusy) {
                groupGlassBackdrop.triggerRipple();
            }
            groupDialog._wasOwnerProgressVisible = nowBusy;
        }
    }

    Component.onCompleted: {
        if (Plasmoid && typeof Plasmoid.setPopupWindow === "function") {
            Plasmoid.setPopupWindow(groupDialog);
        }
        syncSlideAnimation();
    }

    function syncSlideAnimation() {
        // Always disable KWin's fixed-duration Sliding Popups effect on this dialog so our
        // QML slide animation honors the user's exact slideDurationMs (including 0ms Instant).
        if (Plasmoid && typeof Plasmoid.setPopupSlideAnimation === "function") {
            const edge = rootRef ? rootRef.dockEdge : 0;
            Plasmoid.setPopupSlideAnimation(edge, false);
        }
    }

    onDurationFactorChanged: syncSlideAnimation()
    onSlideDurationMsChanged: syncSlideAnimation()
    onLocationChanged: syncSlideAnimation()

    onOwnerHoveredChanged: updateDismissState()
    onInPopupBridgeChanged: updateDismissState()
    onPopupHoveredChanged: updateDismissState()

    readonly property int childWindowCount: windowGroup.count
    readonly property bool usePreviewCards: Plasmoid.configuration.showWindowPreviews
        && childWindowCount > 0
        && childWindowCount <= 5

    // Tooltip window role ensures KWin's HighlightWindow effect does not fade out this popup.
    type: PlasmaCore.Dialog.Tooltip
    location: Plasmoid.location
    floating: useLiquidGlass ? 0 : Kirigami.Units.smallSpacing
    backgroundHints: useLiquidGlass ? PlasmaCore.Dialog.NoBackground : PlasmaCore.Dialog.StandardBackground
    hideOnWindowDeactivate: pinned && !suppressDeactivateClose

    onVisibleChanged: {
        if (visible) {
            syncSlideAnimation();
            if (durationFactor > 0 && slideDurationMs > 0) {
                openAnim.restart();
            } else {
                openAnim.stop();
                cardHost.scale = 1.0;
                cardHost.opacity = 1.0;
                slideTranslate.x = 0;
                slideTranslate.y = 0;
            }
        } else {
            openAnim.stop();
            clearWindowHighlight();
            dismissTimer.stop();
            deactivateSuppressTimer.stop();
            suppressDeactivateClose = false;
            if (rootRef && rootRef.activeInteractiveTooltipOwner === ownerDelegate) {
                rootRef.activeInteractiveTooltipOwner = null;
                rootRef.clearTooltipSwitchLock();
            }
            ownerDelegate = null;
            pinned = false;
            parentRow = -1;
        }
    }

    onWidthChanged: {
        if (visible && rootRef && rootRef.activeInteractiveTooltipOwner === ownerDelegate) {
            rootRef.activeTooltipWidth = width;
        }
    }

    onHeightChanged: {
        if (visible && rootRef && rootRef.activeInteractiveTooltipOwner === ownerDelegate) {
            rootRef.activeTooltipHeight = height;
        }
    }

    Component.onDestruction: clearWindowHighlight()

    function updateDismissState() {
        if (!visible) {
            dismissTimer.stop();
            return;
        }
        if (popupHovered || ownerHovered || inPopupBridge) {
            dismissTimer.stop();
            return;
        }
        dismissTimer.restart();
    }

    function highlightWindow(winId) {
        if (!Plasmoid.configuration.highlightWindows
            || !Plasmoid
            || typeof Plasmoid.highlightWindows !== "function") {
            return;
        }
        const idStr = String(winId || "");
        if (!idStr) {
            return;
        }
        highlightedWinId = idStr;
        Plasmoid.highlightWindows([idStr]);
    }

    function clearWindowHighlight(onlyForWinId) {
        if (onlyForWinId !== undefined && highlightedWinId !== String(onlyForWinId || "")) {
            return;
        }
        if (highlightedWinId.length === 0) {
            return;
        }
        highlightedWinId = "";
        if (Plasmoid && typeof Plasmoid.highlightWindows === "function") {
            Plasmoid.highlightWindows([]);
        }
    }

    function scheduleHoverOpen(delegateItem, immediate) {
        if (!delegateItem || !delegateItem.isGroupedTask) {
            return;
        }
        if (visible && ownerDelegate === delegateItem) {
            hoverOpenTimer.stop();
            pendingHoverDelegate = null;
            updateDismissState();
            return;
        }
        pendingHoverDelegate = delegateItem;
        if (visible || immediate || hoverOpenDelayMs <= 0) {
            openForDelegate(delegateItem, false);
        } else {
            hoverOpenTimer.restart();
        }
    }

    function cancelHoverOpen(delegateItem) {
        if (pendingHoverDelegate === delegateItem) {
            pendingHoverDelegate = null;
            hoverOpenTimer.stop();
        }
    }

    function notifyOwnerExited(delegateItem) {
        cancelHoverOpen(delegateItem);
        if (visible && ownerDelegate === delegateItem) {
            updateDismissState();
        }
    }

    function notifyDockExited() {
        hoverOpenTimer.stop();
        pendingHoverDelegate = null;
        if (visible) {
            updateDismissState();
        }
    }

    function notifyOwnerDestroyed(delegateItem) {
        cancelHoverOpen(delegateItem);
        if (ownerDelegate === delegateItem) {
            closePopup();
        }
    }

    function handleIconClick(delegateItem) {
        if (!delegateItem || !tasksModelRef) {
            return;
        }
        hoverOpenTimer.stop();
        pendingHoverDelegate = null;

        if (visible && ownerDelegate === delegateItem) {
            if (pinned) {
                // Already pinned for this icon: cycle windows using the regular cycling logic
                // while keeping the popup open so the user can see/continue cycling.
                suppressDeactivateClose = true;
                deactivateSuppressTimer.restart();
                if (rootRef && typeof rootRef.activateTaskAtIndex === "function") {
                    rootRef.activateTaskAtIndex(delegateItem.taskIndex);
                }
                updateDismissState();
                return;
            }
            // Already open from hover: promote in-place to pinned mode (zero flash / geometry jump).
            pinned = true;
            dismissTimer.stop();
            requestActivate();
            contentRoot.forceActiveFocus();
            updateDismissState();
            return;
        }

        openForDelegate(delegateItem, true);
    }

    function openForDelegate(delegateItem, asPinned) {
        if (!delegateItem || !tasksModelRef) {
            return;
        }
        const shouldPin = (asPinned === undefined) ? true : Boolean(asPinned);
        hoverOpenTimer.stop();
        pendingHoverDelegate = null;
        dismissTimer.stop();
        suppressDeactivateClose = false;

        visualParent = delegateItem;
        ownerDelegate = delegateItem;
        groupTitle = delegateItem.appName || delegateItem.displayTitle;
        groupIcon = delegateItem.decorationIcon;
        groupCount = delegateItem.childCount || 0;
        pinned = shouldPin;

        // Enable windowGroup before showing so implicitWidth/implicitHeight are already final
        // when Dialog computes its initial geometry and Wayland popup position.
        parentRow = delegateItem.taskIndex;
        syncSlideAnimation();
        visible = true;

        if (rootRef && typeof rootRef.beginInteractiveTooltip === "function") {
            rootRef.beginInteractiveTooltip(delegateItem, contentRoot.implicitWidth, contentRoot.implicitHeight);
        }
        if (pinned) {
            requestActivate();
            contentRoot.forceActiveFocus();
        }
        updateDismissState();
    }

    function closePopup() {
        hoverOpenTimer.stop();
        pendingHoverDelegate = null;
        dismissTimer.stop();
        visible = false;
    }

    function cleanWindowTitle(rawTitle) {
        const title = String(rawTitle || "").trim();
        if (!title) {
            return groupTitle;
        }
        const suffixes = [" — " + groupTitle, " - " + groupTitle, " – " + groupTitle];
        for (let i = 0; i < suffixes.length; ++i) {
            if (groupTitle.length > 0 && title.endsWith(suffixes[i]) && title.length > suffixes[i].length) {
                return title.slice(0, title.length - suffixes[i].length).trim();
            }
        }
        return title;
    }

    readonly property TaskGroupWindows _windowGroup: TaskGroupWindows {
        id: windowGroup
        tasksModel: groupDialog.tasksModelRef
        row: groupDialog.parentRow
        enabled: groupDialog.parentRow >= 0

        onCountChanged: {
            if (groupDialog.visible && count <= 1) {
                groupDialog.closePopup();
            }
        }
    }

    mainItem: Item {
        id: contentRoot
        readonly property int edge: groupDialog.rootRef ? groupDialog.rootRef.dockEdge : 0
        readonly property int runway: groupDialog.useLiquidGlass ? 14 : 0
        readonly property int padLeft: edge === 2 ? runway : 0
        readonly property int padRight: edge === 3 ? runway : 0
        readonly property int padTop: edge === 1 ? runway : 0
        readonly property int padBottom: edge === 0 ? runway : 0
        readonly property int contentPadding: groupDialog.useLiquidGlass
            ? (Kirigami.Units.largeSpacing + Kirigami.Units.mediumSpacing)
            : Kirigami.Units.largeSpacing
        readonly property real cardWidth: Math.max(280, mainColumn.implicitWidth + contentPadding * 2)
        readonly property real cardHeight: mainColumn.implicitHeight + contentPadding * 2
        implicitWidth: cardWidth + padLeft + padRight
        implicitHeight: cardHeight + padTop + padBottom
        Layout.minimumWidth: implicitWidth
        Layout.maximumWidth: implicitWidth
        Layout.minimumHeight: implicitHeight
        Layout.maximumHeight: implicitHeight

        Keys.onEscapePressed: groupDialog.closePopup()

        Timer {
            id: hoverOpenTimer
            interval: groupDialog.hoverOpenDelayMs
            repeat: false
            onTriggered: {
                const target = groupDialog.pendingHoverDelegate;
                groupDialog.pendingHoverDelegate = null;
                if (target && target.isGroupedTask && target.containsPointer && !target.tooltipBlockedByDiagonalMove) {
                    groupDialog.openForDelegate(target, false);
                }
            }
        }

        Timer {
            id: dismissTimer
            interval: groupDialog.leaveDismissMs
            repeat: false
            onTriggered: {
                if (!groupDialog.popupHovered && !groupDialog.ownerHovered && !groupDialog.inPopupBridge) {
                    groupDialog.closePopup();
                }
            }
        }

        Timer {
            id: deactivateSuppressTimer
            interval: 250
            repeat: false
            onTriggered: groupDialog.suppressDeactivateClose = false
        }

        Item {
            id: cardHost
            x: contentRoot.padLeft
            y: contentRoot.padTop
            width: contentRoot.cardWidth
            height: contentRoot.cardHeight
            transformOrigin: Item.Center
            transform: Translate { id: slideTranslate }

            ParallelAnimation {
                id: openAnim
                readonly property int slideMs: Math.max(1, Math.round(groupDialog.slideDurationMs * groupDialog.durationFactor))
                readonly property int fadeMs: Math.max(1, Math.round(groupDialog.slideDurationMs * 0.75 * groupDialog.durationFactor))
                NumberAnimation {
                    target: slideTranslate
                    property: "x"
                    from: contentRoot.edge === 2 ? -14 : (contentRoot.edge === 3 ? 14 : 0)
                    to: 0
                    duration: openAnim.slideMs
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    target: slideTranslate
                    property: "y"
                    from: contentRoot.edge === 1 ? -14 : (contentRoot.edge === 0 ? 14 : 0)
                    to: 0
                    duration: openAnim.slideMs
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    target: cardHost
                    property: "scale"
                    from: 0.94
                    to: 1.0
                    duration: openAnim.slideMs
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    target: cardHost
                    property: "opacity"
                    from: 0.0
                    to: 1.0
                    duration: openAnim.fadeMs
                    easing.type: Easing.OutCubic
                }
            }

            PopupGlassBackdrop {
                id: groupGlassBackdrop
                anchors.fill: parent
                glassEnabled: groupDialog.useLiquidGlass && groupDialog.visible
                glassParameters: groupDialog.rootRef ? (groupDialog.rootRef.popupGlassParameters || ({})) : ({})
                cornerRadius: Math.min(18, Math.max(12, Plasmoid.configuration.pillCornerRadius))
                windowType: "tooltip"
                shimmerActive: groupDialog.visible && groupDialog.ownerBusy && groupDialog.durationFactor > 0
                shimmerColor: "#ffffff"
                shimmerDuration: Math.max(800, Math.round(2400 * Math.max(0.25, groupDialog.durationFactor)))
                rippleColor: "#ffffff"
                rippleDuration: Math.max(350, Math.round(925 * Math.max(0.25, groupDialog.durationFactor)))
            }

            ColumnLayout {
                id: mainColumn
                anchors.fill: parent
                anchors.margins: contentRoot.contentPadding
                spacing: Kirigami.Units.smallSpacing
            transformOrigin: {
                const edge = groupDialog.rootRef ? groupDialog.rootRef.dockEdge : 0;
                switch (edge) {
                case 1: return Item.Top;
                case 2: return Item.Left;
                case 3: return Item.Right;
                default: return Item.Bottom;
                }
            }

            // Header: app icon + app name + open window count
            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Icon {
                    Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                    Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                    source: groupDialog.groupIcon
                    visible: Boolean(groupDialog.groupIcon)
                }

                PlasmaComponents3.Label {
                    Layout.fillWidth: true
                    text: groupDialog.groupTitle
                    font.bold: true
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }

                PlasmaComponents3.Label {
                    text: i18np("%1 window", "%1 windows", groupDialog.childWindowCount > 0 ? groupDialog.childWindowCount : groupDialog.groupCount)
                    opacity: 0.65
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                }
            }

            Kirigami.Separator {
                Layout.fillWidth: true
            }

            // Preview card grid (when window previews are enabled and <= 5 windows)
            RowLayout {
                visible: groupDialog.usePreviewCards
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                Repeater {
                    model: groupDialog.usePreviewCards ? windowGroup.count : 0

                    delegate: Rectangle {
                        id: cardDelegate
                        required property int index
                        readonly property var model: windowGroup.windows[index] || ({})

                        readonly property string winUuid: (model.WinIdList && model.WinIdList.length > 0)
                            ? String(model.WinIdList[0])
                            : ""
                        readonly property bool isActiveWin: Boolean(model.IsActive)
                        readonly property bool isMinWin: Boolean(model.IsMinimized)
                        readonly property bool cardHovered: cardMouseArea.containsMouse || cardCloseBtn.hovered

                        onCardHoveredChanged: {
                            if (cardHovered) {
                                groupDialog.highlightWindow(winUuid);
                            } else {
                                groupDialog.clearWindowHighlight(winUuid);
                            }
                        }

                        Layout.preferredWidth: 210
                        Layout.preferredHeight: 158
                        radius: Kirigami.Units.cornerRadius
                        color: cardHovered
                            ? Qt.rgba(Kirigami.Theme.highlightColor.r, Kirigami.Theme.highlightColor.g, Kirigami.Theme.highlightColor.b, 0.16)
                            : (isActiveWin
                                ? Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.08)
                                : Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.03))
                        border.width: isActiveWin || cardHovered ? 1 : 0
                        border.color: isActiveWin
                            ? Kirigami.Theme.highlightColor
                            : Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.25)

                        MouseArea {
                            id: cardMouseArea
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                            cursorShape: Qt.PointingHandCursor
                            onClicked: function(mouse) {
                                if (!groupDialog.tasksModelRef) {
                                    return;
                                }
                                groupDialog.clearWindowHighlight();
                                const idx = windowGroup.modelIndex(cardDelegate.index);
                                if (mouse.button === Qt.MiddleButton) {
                                    groupDialog.tasksModelRef.requestClose(idx);
                                } else {
                                    groupDialog.tasksModelRef.requestActivate(idx);
                                    groupDialog.closePopup();
                                }
                            }
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: Kirigami.Units.smallSpacing
                            spacing: Kirigami.Units.smallSpacing

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Kirigami.Units.smallSpacing

                                PlasmaComponents3.Label {
                                    Layout.fillWidth: true
                                    text: groupDialog.cleanWindowTitle(cardDelegate.model.display)
                                    font.bold: cardDelegate.isActiveWin
                                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                                    elide: Text.ElideRight
                                    maximumLineCount: 1
                                    opacity: cardDelegate.isMinWin ? 0.6 : 1.0
                                }

                                PlasmaComponents3.ToolButton {
                                    id: cardCloseBtn
                                    icon.name: "window-close-symbolic"
                                    display: PlasmaComponents3.AbstractButton.IconOnly
                                    flat: true
                                    implicitWidth: 22
                                    implicitHeight: 22
                                    opacity: cardDelegate.cardHovered ? 1.0 : 0.45
                                    Behavior on opacity { enabled: groupDialog.durationFactor > 0; NumberAnimation { duration: Math.round(100 * groupDialog.durationFactor) } }
                                    onClicked: {
                                        if (!groupDialog.tasksModelRef) {
                                            return;
                                        }
                                        groupDialog.clearWindowHighlight();
                                        const idx = windowGroup.modelIndex(cardDelegate.index);
                                        groupDialog.tasksModelRef.requestClose(idx);
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                radius: groupDialog.useLiquidGlass ? 8 : Math.max(2, Kirigami.Units.cornerRadius - 2)
                                color: Qt.rgba(0, 0, 0, groupDialog.useLiquidGlass ? 0.22 : 0.28)
                                border.width: groupDialog.useLiquidGlass ? 1 : 0
                                border.color: Qt.rgba(1, 1, 1, 0.10)
                                clip: true

                                Loader {
                                    id: cardPipeWireLoader
                                    anchors.fill: parent
                                    active: groupDialog.visible
                                        && groupDialog.usePreviewCards
                                        && cardDelegate.winUuid.length > 0
                                    sourceComponent: PipeWire.PipeWireSourceItem {
                                        anchors.fill: parent
                                        nodeId: cardScreencast.nodeId

                                        TaskManager.ScreencastingRequest {
                                            id: cardScreencast
                                            uuid: cardDelegate.winUuid
                                        }
                                    }
                                }

                                ThumbnailShimmer {
                                    anchors.fill: parent
                                    active: !cardPipeWireLoader.item || !cardPipeWireLoader.item.ready
                                    iconSource: cardDelegate.model.decoration
                                    durationFactor: groupDialog.durationFactor
                                }
                            }
                        }
                    }
                }
            }

            // Full-height vertical window list (fallback when previews disabled or > 5 windows)
            ColumnLayout {
                visible: !groupDialog.usePreviewCards
                Layout.fillWidth: true
                Layout.minimumWidth: 300
                spacing: 2

                Repeater {
                    model: !groupDialog.usePreviewCards ? windowGroup.count : 0

                    delegate: PlasmaComponents3.ItemDelegate {
                        id: rowDelegate
                        required property int index
                        readonly property var model: windowGroup.windows[index] || ({})
                        readonly property string winUuid: (model.WinIdList && model.WinIdList.length > 0)
                            ? String(model.WinIdList[0])
                            : ""
                        readonly property bool rowHovered: hovered || closeBtn.hovered

                        onRowHoveredChanged: {
                            if (rowHovered) {
                                groupDialog.highlightWindow(winUuid);
                            } else {
                                groupDialog.clearWindowHighlight(winUuid);
                            }
                        }

                        Layout.fillWidth: true
                        implicitHeight: Math.max(36, rowLayout.implicitHeight + Kirigami.Units.smallSpacing * 2)
                        highlighted: Boolean(model.IsActive)
                        hoverEnabled: true

                        Rectangle {
                            visible: Boolean(rowDelegate.model.IsActive)
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            width: 3
                            height: parent.height * 0.55
                            radius: 1.5
                            color: Kirigami.Theme.highlightColor
                        }

                        contentItem: RowLayout {
                            id: rowLayout
                            spacing: Kirigami.Units.smallSpacing

                            Kirigami.Icon {
                                Layout.leftMargin: 2
                                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                                source: rowDelegate.model.decoration
                                opacity: rowDelegate.model.IsMinimized ? 0.55 : 1.0
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0

                                PlasmaComponents3.Label {
                                    Layout.fillWidth: true
                                    text: groupDialog.cleanWindowTitle(rowDelegate.model.display)
                                    font.bold: Boolean(rowDelegate.model.IsActive)
                                    elide: Text.ElideRight
                                    maximumLineCount: 1
                                    opacity: rowDelegate.model.IsMinimized ? 0.6 : 1.0
                                }

                                PlasmaComponents3.Label {
                                    Layout.fillWidth: true
                                    visible: Boolean(rowDelegate.model.IsMinimized)
                                    text: i18n("Minimized")
                                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                                    opacity: 0.55
                                    elide: Text.ElideRight
                                    maximumLineCount: 1
                                }
                            }

                            PlasmaComponents3.ToolButton {
                                id: closeBtn
                                icon.name: "window-close-symbolic"
                                display: PlasmaComponents3.AbstractButton.IconOnly
                                flat: true
                                implicitWidth: Kirigami.Units.iconSizes.smallMedium + 6
                                implicitHeight: Kirigami.Units.iconSizes.smallMedium + 6
                                opacity: rowDelegate.rowHovered ? 1.0 : 0.45
                                Behavior on opacity { enabled: groupDialog.durationFactor > 0; NumberAnimation { duration: Math.round(100 * groupDialog.durationFactor) } }
                                onClicked: {
                                    if (!groupDialog.tasksModelRef) {
                                        return;
                                    }
                                    groupDialog.clearWindowHighlight();
                                    const idx = windowGroup.modelIndex(rowDelegate.index);
                                    groupDialog.tasksModelRef.requestClose(idx);
                                }
                            }
                        }

                        TapHandler {
                            acceptedButtons: Qt.MiddleButton
                            onTapped: {
                                if (!groupDialog.tasksModelRef) {
                                    return;
                                }
                                groupDialog.clearWindowHighlight();
                                const idx = windowGroup.modelIndex(rowDelegate.index);
                                groupDialog.tasksModelRef.requestClose(idx);
                            }
                        }

                        onClicked: {
                            if (!groupDialog.tasksModelRef) {
                                return;
                            }
                            groupDialog.clearWindowHighlight();
                            const idx = windowGroup.modelIndex(rowDelegate.index);
                            groupDialog.tasksModelRef.requestActivate(idx);
                            groupDialog.closePopup();
                        }
                    }
                }
            }
        }
        }
    }
}
