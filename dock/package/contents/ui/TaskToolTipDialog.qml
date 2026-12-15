// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasmoid

// Dedicated PlasmaCore.Dialog for single-app hover tooltips (closed launchers, single windows,
// and MPRIS media players). Owns its own window so it can render with Fluctus Liquid Glass
// (NoBackground + PopupGlassBackdrop) without affecting other Plasma widgets' shared ToolTipDialog.
PlasmaCore.Dialog {
    id: tipDialog

    property int hoverOpenDelayMs: 250
    property int leaveDismissMs: 280
    property int slideDurationMs: 160
    property bool morphEnabled: true
    property int morphDurationMs: 220

    property var rootRef
    property var tasksModelRef
    property var mprisModelRef
    property var groupDialogRef
    property int mprisRevision: 0
    property real durationFactor: 1.0
    property bool showWindowPreviews: true
    property bool highlightWindows: true

    property var ownerDelegate: null
    property var pendingHoverDelegate: null
    readonly property bool ownerHovered: Boolean(ownerDelegate && ownerDelegate.containsPointer)
    readonly property bool inPopupBridge: Boolean(rootRef && rootRef.pointerInPopupBridge)

    readonly property bool popupHovered: Boolean(Plasmoid && Plasmoid.tooltipPopupHovered)
    readonly property bool useLiquidGlass: Boolean(rootRef && rootRef.popupLiquidGlassEnabled)
    // A stack gets a name-only tip (name and app count, no previews, nothing clickable).
    readonly property bool nameOnly: Boolean(ownerDelegate && ownerDelegate.isStack)
    readonly property bool isInteractive: Boolean(ownerDelegate && !nameOnly
        && (ownerDelegate.isWindow || ownerDelegate.isGroupParent || toolTipContent.hasMpris))
    readonly property bool ownerBusy: Boolean(ownerDelegate && (ownerDelegate.smartProgressVisible || ownerDelegate.isStartup))
    readonly property int effectiveMorphMs: (morphEnabled && durationFactor > 0 && morphDurationMs > 0)
        ? Math.max(1, Math.round(morphDurationMs * durationFactor))
        : 0
    property bool _morphReady: false
    property bool _wasOwnerProgressVisible: false
    property bool _progressRecentlyCompleted: false

    onOwnerDelegateChanged: {
        _wasOwnerProgressVisible = Boolean(ownerDelegate && ownerDelegate.smartProgressVisible);
        _progressRecentlyCompleted = false;
    }

    readonly property Connections _ownerBusyConnections: Connections {
        target: tipDialog.ownerDelegate
        ignoreUnknownSignals: true
        function onSmartProgressVisibleChanged() {
            const nowBusy = Boolean(tipDialog.ownerDelegate && tipDialog.ownerDelegate.smartProgressVisible);
            if (tipDialog.visible && tipDialog._wasOwnerProgressVisible && !nowBusy) {
                tipDialog._progressRecentlyCompleted = true;
                glassBackdrop.triggerRipple();
            } else if (nowBusy) {
                tipDialog._progressRecentlyCompleted = false;
            }
            tipDialog._wasOwnerProgressVisible = nowBusy;
        }
    }

    type: PlasmaCore.Dialog.Tooltip
    location: Plasmoid.location
    floating: useLiquidGlass ? 0 : Kirigami.Units.smallSpacing
    backgroundHints: useLiquidGlass ? PlasmaCore.Dialog.NoBackground : PlasmaCore.Dialog.StandardBackground
    hideOnWindowDeactivate: false

    Component.onCompleted: {
        if (Plasmoid && typeof Plasmoid.setTooltipPopupWindow === "function") {
            Plasmoid.setTooltipPopupWindow(tipDialog);
        }
        syncSlideAnimation();
    }

    function syncSlideAnimation() {
        // Always disable KWin's fixed-duration Sliding Popups effect on this dialog so our
        // QML slide animation honors the user's exact slideDurationMs (including 0ms Instant).
        if (Plasmoid && typeof Plasmoid.setTooltipPopupSlideAnimation === "function") {
            const edge = rootRef ? rootRef.dockEdge : 0;
            Plasmoid.setTooltipPopupSlideAnimation(edge, false);
        }
    }

    onDurationFactorChanged: syncSlideAnimation()
    onSlideDurationMsChanged: syncSlideAnimation()
    onLocationChanged: syncSlideAnimation()
    onOwnerHoveredChanged: updateDismissState()
    onInPopupBridgeChanged: updateDismissState()
    onPopupHoveredChanged: updateDismissState()

    onVisibleChanged: {
        if (rootRef) {
            rootRef.dockToolTipShown = visible;
        }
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
            morphArmTimer.restart();
        } else {
            morphArmTimer.stop();
            _morphReady = false;
            openAnim.stop();
            toolTipContent.clearWindowHighlight();
            dismissTimer.stop();
            if (rootRef && rootRef.activeInteractiveTooltipOwner === ownerDelegate) {
                rootRef.activeInteractiveTooltipOwner = null;
                rootRef.clearTooltipSwitchLock();
            }
            ownerDelegate = null;
            _progressRecentlyCompleted = false;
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

    Component.onDestruction: toolTipContent.clearWindowHighlight()

    function updateDismissState() {
        if (!visible) {
            dismissTimer.stop();
            return;
        }
        if (ownerHovered || popupHovered || inPopupBridge) {
            dismissTimer.stop();
            return;
        }
        const onDock = Boolean(rootRef && rootRef.dockHovered);
        // While the pointer is still moving across the dock (crossing gaps between icons),
        // keep the hover session alive so moving left/right hands off seamlessly to neighbors.
        dismissTimer.interval = (isInteractive || onDock) ? Math.max(180, leaveDismissMs) : 90;
        dismissTimer.restart();
    }

    function scheduleHoverOpen(delegateItem, immediate) {
        // A stack this dock doesn't own is inert and gets no tooltip.
        if (!delegateItem || delegateItem.isGroupedTask || (delegateItem.isStack && !delegateItem.stackKnown)) {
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
            openForDelegate(delegateItem);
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

    function openForDelegate(delegateItem) {
        // A stack shows StackNameTip, never ToolTipDelegate (whose launcher area would activate
        // the anchor); a stack this dock doesn't own gets none.
        if (!delegateItem || delegateItem.isGroupedTask || (delegateItem.isStack && !delegateItem.stackKnown)) {
            return;
        }
        hoverOpenTimer.stop();
        pendingHoverDelegate = null;
        dismissTimer.stop();

        if (groupDialogRef && groupDialogRef.visible) {
            groupDialogRef.closePopup();
        }

        const wasVisible = visible;
        const switchingOwner = wasVisible && ownerDelegate !== delegateItem;
        if (switchingOwner) {
            toolTipContent.clearWindowHighlight();
        }
        if (!wasVisible) {
            _morphReady = false;
        }

        // Update visualParent BEFORE ownerDelegate so PlasmaCore.Dialog moves to the new icon
        // before content size changes (avoids a 1-frame position shift over the old icon).
        visualParent = delegateItem;
        ownerDelegate = delegateItem;

        syncSlideAnimation();
        visible = true;

        if (rootRef) {
            if (isInteractive && typeof rootRef.beginInteractiveTooltip === "function") {
                rootRef.beginInteractiveTooltip(delegateItem, contentRoot.implicitWidth, contentRoot.implicitHeight);
            } else if (rootRef.activeInteractiveTooltipOwner !== delegateItem) {
                rootRef.activeInteractiveTooltipOwner = null;
                rootRef.clearTooltipSwitchLock();
            }
        }
        updateDismissState();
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

    function closePopup() {
        hoverOpenTimer.stop();
        pendingHoverDelegate = null;
        dismissTimer.stop();
        visible = false;
    }

    readonly property Timer _hoverOpenTimer: Timer {
        id: hoverOpenTimer
        interval: Math.max(0, tipDialog.hoverOpenDelayMs)
        repeat: false
        onTriggered: {
            const target = tipDialog.pendingHoverDelegate;
            tipDialog.pendingHoverDelegate = null;
            if (target && target.containsPointer && !target.isGroupedTask && !target.tooltipBlockedByDiagonalMove) {
                tipDialog.openForDelegate(target);
            }
        }
    }

    readonly property Timer _morphArmTimer: Timer {
        id: morphArmTimer
        interval: 60
        repeat: false
        onTriggered: {
            if (tipDialog.visible) {
                tipDialog._morphReady = true;
            }
        }
    }

    readonly property Timer _dismissTimer: Timer {
        id: dismissTimer
        interval: Math.max(50, tipDialog.leaveDismissMs)
        repeat: false
        onTriggered: {
            if (tipDialog.visible && !tipDialog.ownerHovered && !tipDialog.popupHovered && !tipDialog.inPopupBridge) {
                tipDialog.visible = false;
            }
        }
    }

    mainItem: Item {
        id: contentRoot
        readonly property int edge: tipDialog.rootRef ? tipDialog.rootRef.dockEdge : 0
        // Reserve transparent slide runway on the dock-facing side when using Liquid Glass
        // (NoBackground) so the entire glass card glides in without getting clipped.
        readonly property int runway: tipDialog.useLiquidGlass ? 14 : 0
        readonly property int padLeft: edge === 2 ? runway : 0
        readonly property int padRight: edge === 3 ? runway : 0
        readonly property int padTop: edge === 1 ? runway : 0
        readonly property int padBottom: edge === 0 ? runway : 0

        readonly property real targetW: Math.max(1, Math.round(tipDialog.nameOnly ? stackNameTip.implicitWidth : toolTipContent.implicitWidth))
        readonly property real targetH: Math.max(1, Math.round(tipDialog.nameOnly ? stackNameTip.implicitHeight : toolTipContent.implicitHeight))

        // Keep cardHost anchored at (padLeft, padTop) and size contentRoot directly to the
        // morphed card dimensions. Fluctus Glass reads exact card geometry from the surface's
        // blur region (committed atomically with each Wayland frame) and matches via kShapes,
        // so keeping origin fixed at (padLeft, padTop) prevents disjoint-rect drops and
        // end-of-morph envelope position shifts.
        implicitWidth: Math.max(1, Math.round(cardHost.width)) + padLeft + padRight
        implicitHeight: Math.max(1, Math.round(cardHost.height)) + padTop + padBottom
        Layout.minimumWidth: implicitWidth
        Layout.maximumWidth: implicitWidth
        Layout.minimumHeight: implicitHeight
        Layout.maximumHeight: implicitHeight

        Item {
            id: cardHost
            x: contentRoot.padLeft
            y: contentRoot.padTop
            width: contentRoot.targetW
            height: contentRoot.targetH
            transformOrigin: Item.Center
            transform: Translate { id: slideTranslate }

            Behavior on width {
                enabled: tipDialog.visible && tipDialog._morphReady && tipDialog.effectiveMorphMs > 0
                NumberAnimation {
                    duration: tipDialog.effectiveMorphMs
                    easing.type: Easing.OutCubic
                }
            }

            Behavior on height {
                enabled: tipDialog.visible && tipDialog._morphReady && tipDialog.effectiveMorphMs > 0
                NumberAnimation {
                    duration: tipDialog.effectiveMorphMs
                    easing.type: Easing.OutCubic
                }
            }

            ParallelAnimation {
                id: openAnim
                readonly property real df: Math.max(0.01, tipDialog.durationFactor)
                readonly property int slideMs: Math.max(1, Math.round(tipDialog.slideDurationMs * df))
                readonly property int fadeMs: Math.max(1, Math.round(tipDialog.slideDurationMs * 0.75 * df))
                readonly property real travel: 14
                readonly property real startX: contentRoot.edge === 2 ? -travel : (contentRoot.edge === 3 ? travel : 0)
                readonly property real startY: contentRoot.edge === 1 ? -travel : (contentRoot.edge === 0 ? travel : 0)

                NumberAnimation {
                    target: cardHost
                    property: "opacity"
                    from: 0.0
                    to: 1.0
                    duration: openAnim.fadeMs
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
                    target: slideTranslate
                    property: "x"
                    from: openAnim.startX
                    to: 0
                    duration: openAnim.slideMs
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    target: slideTranslate
                    property: "y"
                    from: openAnim.startY
                    to: 0
                    duration: openAnim.slideMs
                    easing.type: Easing.OutCubic
                }
            }

            PopupGlassBackdrop {
                id: glassBackdrop
                anchors.fill: parent
                glassEnabled: tipDialog.useLiquidGlass && tipDialog.visible
                glassParameters: tipDialog.rootRef ? (tipDialog.rootRef.popupGlassParameters || ({})) : ({})
                cornerRadius: Math.min(16, Math.max(10, Plasmoid.configuration.pillCornerRadius))
                windowType: "tooltip"
                shimmerActive: tipDialog.visible && tipDialog.ownerBusy && tipDialog.durationFactor > 0
                shimmerColor: "#ffffff"
                shimmerDuration: Math.max(800, Math.round(2400 * Math.max(0.25, tipDialog.durationFactor)))
                rippleColor: "#ffffff"
                rippleDuration: Math.max(350, Math.round(925 * Math.max(0.25, tipDialog.durationFactor)))
            }

            Item {
                id: contentClip
                anchors.fill: parent
                clip: true

                StackNameTip {
                    id: stackNameTip
                    anchors.centerIn: parent
                    visible: tipDialog.nameOnly
                    liquidGlass: tipDialog.useLiquidGlass
                    title: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.stackTooltipTitle : ""
                    subtitle: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.stackTooltipSubtitle : ""
                }

                ToolTipDelegate {
                    id: toolTipContent
                    visible: !tipDialog.nameOnly
                    enabled: !tipDialog.nameOnly
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 0
                    width: implicitWidth
                    height: implicitHeight
                    tasksModelRef: tipDialog.tasksModelRef
                    modelIndex: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.modelIndex : null
                    taskIndex: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.taskIndex : -1
                    displayTitle: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.displayTitle : ""
                    appName: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.appName : ""
                    genericName: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.genericName : ""
                    decorationIcon: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.decorationIcon : ""
                    isWindow: tipDialog.ownerDelegate ? Boolean(tipDialog.ownerDelegate.isWindow) : false
                    isGroupParent: tipDialog.ownerDelegate ? Boolean(tipDialog.ownerDelegate.isGroupParent) : false
                    childCount: tipDialog.ownerDelegate ? Number(tipDialog.ownerDelegate.childCount || 0) : 0
                    winIdList: tipDialog.ownerDelegate ? (tipDialog.ownerDelegate.winIdList || []) : []
                    appId: tipDialog.ownerDelegate ? (tipDialog.ownerDelegate.appId || "") : ""
                    appPid: tipDialog.ownerDelegate ? Number(tipDialog.ownerDelegate.appPid || 0) : 0
                    launcherUrl: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.launcherUrl : ""
                    launcherUrlFull: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.launcherUrlFull : ""
                    smartProgressVisible: tipDialog.ownerDelegate ? Boolean(tipDialog.ownerDelegate.smartProgressVisible) : false
                    smartProgress: tipDialog.ownerDelegate ? Number(tipDialog.ownerDelegate.smartProgress || 0.0) : 0.0
                    progressRecentlyCompleted: tipDialog._progressRecentlyCompleted
                    mprisModelRef: tipDialog.mprisModelRef
                    mprisRevision: tipDialog.mprisRevision
                    showPreview: tipDialog.showWindowPreviews
                    highlightWindows: tipDialog.highlightWindows
                    durationFactor: tipDialog.durationFactor
                    liquidGlass: tipDialog.useLiquidGlass

                    onLauncherActivated: tipDialog.closePopup()

                    onImplicitWidthChanged: {
                        if (tipDialog.visible && tipDialog.rootRef && tipDialog.rootRef.activeInteractiveTooltipOwner === tipDialog.ownerDelegate) {
                            tipDialog.rootRef.activeTooltipWidth = implicitWidth;
                        }
                    }
                    onImplicitHeightChanged: {
                        if (tipDialog.visible && tipDialog.rootRef && tipDialog.rootRef.activeInteractiveTooltipOwner === tipDialog.ownerDelegate) {
                            tipDialog.rootRef.activeTooltipHeight = implicitHeight;
                        }
                    }
                }
            }
        }
    }
}
