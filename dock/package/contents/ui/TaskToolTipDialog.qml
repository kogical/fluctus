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
    // Stacks open inside this tooltip. Hovering opens straight into the app grid; with that
    // off, a name-only tip (name and app count) shows and a click grows (or slides, or genies)
    // the card into the grid.
    property bool stackOpenOnHover: false
    property int stackOpenAnimation: 0 // 0 grow out of the tip, 1 slide in, 2 genie
    property int stackOpenDurationMs: 260 // 0 = instant
    property bool stackDigitHints: true // number the apps when Meta+N opens the stack
    property int stackIconSize: 2 // 0 small .. 3 huge
    property int stackColumns: 0 // 0 automatic
    // A stack's own overrides win over the dock's defaults above.
    readonly property var stackOptions: isStackOwner && ownerDelegate.stackOptions ? ownerDelegate.stackOptions : ({})
    function stackOption(name, fallback) {
        const value = stackOptions[name];
        return value !== undefined && value >= 0 ? value : fallback;
    }
    readonly property int openAnimation: stackOption("openAnimation", stackOpenAnimation)
    property bool stackExpanded: false
    // Opened by Meta+N: the card is a focusable popup so 1-9, the arrows, Return and Esc reach the
    // grid. (KWin never gives a tooltip keyboard focus.) The pointer does not dismiss it.
    property bool keyboardMode: false
    property var stackAppsModel: null
    readonly property bool isStackOwner: Boolean(ownerDelegate && ownerDelegate.isStack)
    readonly property bool nameOnly: isStackOwner && !stackExpanded
    readonly property bool showStackGrid: isStackOwner && stackExpanded
    readonly property int stackOpenMs: durationFactor > 0
        ? Math.round(stackOption("openDurationMs", stackOpenDurationMs) * durationFactor) : 0
    readonly property bool genieMode: showStackGrid && openAnimation === 2
    // 1 = fully shown; animated towards 0 to genie the stack into its tile.
    property real genieProgress: 1
    property bool _genieClosing: false
    // Set while the card jumps to a new size without the morph (slide and genie openings).
    property bool _instantResize: false
    // The empty card a hovered stack grows out of (the name tip, drawn without its text).
    property bool _growFromPill: false
    // The stack slides in over its own duration and further than a tooltip does.
    property bool _stackSlide: false
    // A stack's tip is interactive too: the pointer may move onto it, and a click opens the stack.
    readonly property bool isInteractive: Boolean(ownerDelegate
        && (isStackOwner || ownerDelegate.isWindow || ownerDelegate.isGroupParent || toolTipContent.hasMpris))
    readonly property bool ownerBusy: Boolean(ownerDelegate && (ownerDelegate.smartProgressVisible || ownerDelegate.isStartup))
    readonly property int effectiveMorphMs: (morphEnabled && durationFactor > 0 && morphDurationMs > 0)
        ? Math.max(1, Math.round(morphDurationMs * durationFactor))
        : 0
    property bool _morphReady: false
    property bool _wasOwnerProgressVisible: false
    property bool _progressRecentlyCompleted: false

    onOwnerDelegateChanged: {
        stackExpanded = false;
        stackAppsModel = null;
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

    type: keyboardMode ? PlasmaCore.Dialog.AppletPopup : PlasmaCore.Dialog.Tooltip
    location: Plasmoid.location
    floating: useLiquidGlass ? 0 : Kirigami.Units.smallSpacing
    // The genie draws its own background, so the whole card can warp.
    backgroundHints: useLiquidGlass || genieMode ? PlasmaCore.Dialog.NoBackground : PlasmaCore.Dialog.StandardBackground
    hideOnWindowDeactivate: keyboardMode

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
    // When an app's menu closes, the stack closes with it unless the pointer is on its dock tile.
    // The menu held the pointer, so the popup's hover flag is stale: it is cleared, and only real
    // motion over the stack sets it again.
    readonly property bool _appMenuOpen: stackGrid.menuOpen
    on_AppMenuOpenChanged: if (!_appMenuOpen) {
        if (Plasmoid && typeof Plasmoid.resetTooltipPopupHovered === "function") {
            Plasmoid.resetTooltipPopupHovered();
        }
        if (visible && !keyboardMode && !ownerHovered && !inPopupBridge) {
            dismissTimer.stop();
            hideAnimated();
        } else {
            updateDismissState();
        }
    }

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
            genieAnim.stop();
            genieProgress = 1;
            _genieClosing = false;
            _growFromPill = false;
            _stackSlide = false;
            growStartTimer.stop();
            stackExpanded = false;
            stackAppsModel = null;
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
            keyboardMode = false;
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
        if (keyboardMode || ownerHovered || popupHovered || inPopupBridge) {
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
            if (_genieClosing) {
                runGenie(true); // back out of the tile
            }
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
        genieAnim.stop();
        genieProgress = 1;
        _genieClosing = false;
        visible = true;
        // Hover opens straight into the grid; without it the name tip shows until a click.
        if (delegateItem.isStack && stackOption("openOnHover", stackOpenOnHover ? 1 : 0) === 1) {
            beginExpand(!wasVisible);
        }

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
        hideAnimated();
    }

    // Genies an open stack back into its tile; anything else hides at once.
    function hideAnimated() {
        if (visible && genieMode && stackOpenMs > 0) {
            if (!_genieClosing) {
                runGenie(false);
            }
        } else {
            visible = false;
        }
    }

    function runGenie(opening) {
        _genieClosing = !opening;
        genieAnim.stop();
        genieAnim.to = opening ? 1 : 0;
        genieAnim.duration = Math.max(1, Math.round(stackOpenMs * 1.6 * Math.abs(genieAnim.to - genieProgress)));
        genieAnim.start();
    }

    /// Opens the stack's grid in this tooltip (hover or click); a click on an open stack closes it.
    function toggleStack(delegateItem) {
        if (!delegateItem || !delegateItem.isStack || !delegateItem.stackKnown) {
            return;
        }
        if (visible && ownerDelegate === delegateItem && stackExpanded && !_genieClosing) {
            closePopup();
            return;
        }
        const wasVisible = visible;
        if (!visible || ownerDelegate !== delegateItem) {
            openForDelegate(delegateItem); // may already have begun (hover opening)
        }
        if (!stackExpanded && !_growFromPill) {
            beginExpand(!wasVisible);
        }
    }

    /// Starts growing (or sliding, or genie-ing) the open card into the grid. A card that has
    /// just appeared (`fresh`) has nothing to grow from, so it grows out of an empty pill that is
    /// on screen for a frame or two; otherwise it grows from what it shows (the name tip).
    function beginExpand(fresh) {
        if (fresh && openAnimation === 0 && stackOpenMs > 0) {
            _growFromPill = true;
            growStartTimer.restart();
        } else {
            expandStack();
        }
    }

    /// Meta+N on a stack: open it ready for the keyboard, or close it when it is already open.
    function toggleStackFromKeyboard(delegateItem) {
        if (!delegateItem || !delegateItem.isStack || !delegateItem.stackKnown) {
            return;
        }
        if (visible && keyboardMode && ownerDelegate === delegateItem) {
            closePopup();
            return;
        }
        // The window type only changes while hidden, so a hover tip is closed first.
        if (visible) {
            visible = false;
        }
        keyboardMode = true;
        openForDelegate(delegateItem);
        // Straight into the grid, no pill phase: the popup must hold keyboard focus from the
        // start, and the keys go to the grid.
        if (!stackExpanded) {
            growStartTimer.stop();
            _growFromPill = false;
            expandStack();
        }
        Qt.callLater(() => {
            if (tipDialog.visible && tipDialog.keyboardMode) {
                Plasmoid.activatePopupWindow(tipDialog);
                stackGrid.reset();
            }
        });
    }

    function expandStack() {
        if (!visible || !isStackOwner || stackExpanded) {
            if (_genieClosing) {
                runGenie(true);
            }
            return;
        }
        stackAppsModel = Plasmoid.stackAppsModel(ownerDelegate.stackId);
        const animation = stackOpenMs > 0 ? openAnimation : -1;
        _instantResize = animation !== 0;
        if (animation === 2) {
            genieProgress = 0;
        }
        stackExpanded = true;
        Qt.callLater(() => { tipDialog._instantResize = false; });
        if (animation === 1) {
            _stackSlide = true;
            openAnim.restart();
        } else if (animation === 2) {
            runGenie(true);
        }
        if (rootRef && typeof rootRef.beginInteractiveTooltip === "function") {
            rootRef.beginInteractiveTooltip(ownerDelegate, stackGrid.implicitWidth, stackGrid.implicitHeight);
        }
        updateDismissState();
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

    readonly property Timer _growStartTimer: Timer {
        id: growStartTimer
        interval: 40 // the pill is on screen and sized, so the morph has a start
        onTriggered: {
            tipDialog._morphReady = true;
            tipDialog._growFromPill = false;
            if (tipDialog.visible && tipDialog.isStackOwner) {
                tipDialog.expandStack();
            }
        }
    }

    readonly property NumberAnimation _genieAnim: NumberAnimation {
        id: genieAnim
        target: tipDialog
        property: "genieProgress"
        easing.type: Easing.InOutSine
        onFinished: {
            if (tipDialog._genieClosing) {
                tipDialog._genieClosing = false;
                tipDialog.visible = false;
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
            if (tipDialog.visible && !tipDialog.ownerHovered && !tipDialog.popupHovered && !tipDialog.inPopupBridge
                    && !stackGrid.menuOpen) {
                tipDialog.hideAnimated();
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

        readonly property Item shown: tipDialog.showStackGrid ? stackGrid : tipDialog.nameOnly ? stackNameTip : toolTipContent
        readonly property real targetW: Math.max(1, Math.round(shown.implicitWidth))
        readonly property real targetH: Math.max(1, Math.round(shown.implicitHeight))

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
                enabled: tipDialog.visible && tipDialog._morphReady && !tipDialog._instantResize
                    && (tipDialog.showStackGrid ? tipDialog.stackOpenMs > 0 : tipDialog.effectiveMorphMs > 0)
                NumberAnimation {
                    duration: tipDialog.showStackGrid ? tipDialog.stackOpenMs : tipDialog.effectiveMorphMs
                    easing.type: Easing.OutCubic
                }
            }

            Behavior on height {
                enabled: tipDialog.visible && tipDialog._morphReady && !tipDialog._instantResize
                    && (tipDialog.showStackGrid ? tipDialog.stackOpenMs > 0 : tipDialog.effectiveMorphMs > 0)
                NumberAnimation {
                    duration: tipDialog.showStackGrid ? tipDialog.stackOpenMs : tipDialog.effectiveMorphMs
                    easing.type: Easing.OutCubic
                }
            }

            ParallelAnimation {
                id: openAnim
                readonly property real df: Math.max(0.01, tipDialog.durationFactor)
                readonly property int slideMs: tipDialog._stackSlide ? Math.max(1, tipDialog.stackOpenMs)
                    : Math.max(1, Math.round(tipDialog.slideDurationMs * df))
                readonly property int fadeMs: Math.round(slideMs * 0.75)
                readonly property real travel: tipDialog._stackSlide ? Kirigami.Units.gridUnit * 3 : 14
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
                // KWin draws the glass flat behind the window, so it cannot warp with the genie: the
                // (experimental) genie always uses its own plain background instead.
                glassEnabled: tipDialog.useLiquidGlass && tipDialog.visible && !tipDialog.genieMode
                glassParameters: tipDialog.rootRef ? (tipDialog.rootRef.popupGlassParameters || ({})) : ({})
                cornerRadius: Math.min(16, Math.max(10, Plasmoid.configuration.pillCornerRadius))
                windowType: "tooltip"
                shimmerActive: tipDialog.visible && tipDialog.ownerBusy && tipDialog.durationFactor > 0
                shimmerColor: "#ffffff"
                shimmerDuration: Math.max(800, Math.round(2400 * Math.max(0.25, tipDialog.durationFactor)))
                rippleColor: "#ffffff"
                rippleDuration: Math.max(350, Math.round(925 * Math.max(0.25, tipDialog.durationFactor)))
            }

            GenieReveal {
                anchors.fill: parent
                sourceItem: tipDialog.genieMode ? cardBody : null
                progress: tipDialog.genieProgress
                edge: contentRoot.edge
                targetBreadth: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.width : 48
            }

            Item {
                id: cardBody
                anchors.fill: parent

                // The genie's own background (the dialog has none in that mode, glass neither).
                Rectangle {
                    anchors.fill: parent
                    visible: tipDialog.genieMode
                    radius: Kirigami.Units.cornerRadius * 2
                    color: Kirigami.Theme.backgroundColor
                    border.color: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.18)
                }

                Item {
                    id: contentClip
                    anchors.fill: parent
                    clip: true

                    StackGrid {
                        id: stackGrid
                        anchors.centerIn: parent
                        // Fades in while the card grows around it.
                        opacity: tipDialog.showStackGrid ? 1 : 0
                        visible: opacity > 0
                        Behavior on opacity {
                            enabled: tipDialog.openAnimation === 0
                            NumberAnimation { duration: tipDialog.stackOpenMs; easing.type: Easing.OutCubic }
                        }
                        title: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.stackTooltipTitle : ""
                        model: tipDialog.stackAppsModel
                        stackId: tipDialog.isStackOwner ? tipDialog.ownerDelegate.stackId : ""
                        open: tipDialog.visible && tipDialog.showStackGrid
                        showNumbers: tipDialog.keyboardMode
                            && tipDialog.stackOption("digitHints", tipDialog.stackDigitHints ? 1 : 0) === 1
                        iconSizeIndex: tipDialog.stackOption("iconSize", tipDialog.stackIconSize)
                        fixedColumns: tipDialog.stackOption("columns", tipDialog.stackColumns)
                        // The dock's full context menu, as on the dock's own icons.
                        menuOpen: Boolean(tipDialog.rootRef && tipDialog.rootRef.contextMenuOpen)
                        onMenuRequested: cell => {
                            if (tipDialog.rootRef) {
                                tipDialog.rootRef.openStackAppMenu(stackGrid.stackId, cell.storageId,
                                                                   cell.launcherUrl, cell.display, cell);
                            }
                        }
                        onCloseRequested: tipDialog.closePopup()
                        onLaunchRequested: row => {
                            const storageId = tipDialog.stackAppsModel ? tipDialog.stackAppsModel.storageIdAt(row) : "";
                            if (storageId.length > 0 && Plasmoid.launchStackApp(stackGrid.stackId, storageId)) {
                                tipDialog.closePopup();
                            }
                        }
                    }

                    StackNameTip {
                        id: stackNameTip
                        anchors.centerIn: parent
                        visible: tipDialog.nameOnly
                        opacity: tipDialog._growFromPill ? 0 : 1
                        liquidGlass: tipDialog.useLiquidGlass
                        title: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.stackTooltipTitle : ""
                        subtitle: tipDialog.ownerDelegate ? tipDialog.ownerDelegate.stackTooltipSubtitle : ""
                    }
                    // Clicking the name tip grows it into the stack, as clicking the tile does.
                    MouseArea {
                        anchors.fill: parent
                        visible: tipDialog.nameOnly
                        cursorShape: Qt.PointingHandCursor
                        onClicked: tipDialog.expandStack()
                    }

                    ToolTipDelegate {
                        id: toolTipContent
                        visible: !tipDialog.isStackOwner
                        enabled: !tipDialog.isStackOwner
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
}
