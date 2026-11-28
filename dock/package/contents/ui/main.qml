import QtQuick
import QtQuick.Layouts
import QtQuick.Window

import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.kirigami as Kirigami
import org.kde.taskmanager as TaskManager

PlasmoidItem {
    id: root

    Plasmoid.constraintHints: Plasmoid.CanFillArea
    // Removes the hosting panel's own frame/blur/shadow (restored when disabled or removed).
    // FluctusApplet-specific properties are not visible to the statically typed attached
    // Plasmoid object, so bind through an explicit Binding.
    Binding {
        target: Plasmoid
        property: "hidePanelBackground"
        value: Plasmoid.configuration.hidePanelBackground
    }
    preferredRepresentation: fullRepresentation

    readonly property bool isVertical: Plasmoid.formFactor === PlasmaCore.Types.Vertical
    readonly property int dockEdge: {
        switch (Plasmoid.location) {
        case PlasmaCore.Types.TopEdge:
            return 1;
        case PlasmaCore.Types.LeftEdge:
            return 2;
        case PlasmaCore.Types.RightEdge:
            return 3;
        case PlasmaCore.Types.BottomEdge:
        default:
            return 0;
        }
    }
    readonly property bool inEditMode: Boolean(Plasmoid.containment && Plasmoid.containment.corona && Plasmoid.containment.corona.editMode)
    readonly property int backgroundMode: Plasmoid.configuration.backgroundMode
    readonly property int blurStyle: Plasmoid.configuration.blurStyle
    readonly property bool isCustomGlassPill: backgroundMode === 1
    readonly property bool isPlasmaThemePill: backgroundMode === 2
    // Liquid Glass / Crystal rely on a compositor glass effect for real refraction: Fluctus Glass
    // (preferred, renders just the dock) or kwin-effects-glass. Without one the dock uses Frosted.
    readonly property bool liquidGlassAvailable: Plasmoid.glassEffectState === 2
    readonly property bool fluctusGlass: liquidGlassAvailable && Plasmoid.glassProvider === "fluctusglass"
    readonly property int effectiveMaterial: (blurStyle === 1 || blurStyle === 5) && !liquidGlassAvailable ? 0 : blurStyle
    readonly property bool effectiveReducedMotion: Plasmoid.configuration.useSystemAnimationSettings
        ? Boolean(Plasmoid.systemReducedMotion)
        : Plasmoid.configuration.reducedMotion
    readonly property real effectiveAnimationSpeed: effectiveReducedMotion
        ? 0.0
        : (Plasmoid.configuration.useSystemAnimationSettings
            ? Math.max(0.1, Plasmoid.systemAnimationSpeed || 1.0)
            : Math.max(0.1, Plasmoid.configuration.animationSpeed || 1.0))
    readonly property real effectiveDurationFactor: effectiveReducedMotion
        ? 0.0
        : (1.0 / effectiveAnimationSpeed)

    property int smartLauncherRevision: 0
    property int activeDropIndex: -1
    property int externalHoverIndex: -1
    // Safe-triangle grace zone (Linear-style) for interactive preview tooltips:
    // while the pointer traverses the triangle from its exit point on the owner icon
    // to the two near corners of the tooltip popup, neighbor icons cannot hijack it.
    property var activeInteractiveTooltipOwner: null
    property real activeTooltipWidth: 0
    property real activeTooltipHeight: 0
    property bool tooltipSwitchLocked: false
    // Shared Plasma tooltip window is open (reported by TaskDelegate's ToolTipArea).
    property bool dockToolTipShown: false
    property point lastPointer: Qt.point(0, 0)
    property bool hasSafeTriangleApex: false
    property point safeTriangleApex: Qt.point(0, 0)

    function clearTooltipSwitchLock() {
        tooltipSwitchLocked = false;
        hasSafeTriangleApex = false;
        tooltipIdleTimer.stop();
    }

    function beginInteractiveTooltip(owner, tipWidth, tipHeight) {
        activeInteractiveTooltipOwner = owner;
        activeTooltipWidth = tipWidth;
        activeTooltipHeight = tipHeight;
        safeTriangleApex = root.lastPointer;
        hasSafeTriangleApex = true;
        tooltipSwitchLocked = false;
        tooltipIdleTimer.stop();
    }

    function _triSign(p1, p2, p3) {
        return (p1.x - p3.x) * (p2.y - p3.y) - (p2.x - p3.x) * (p1.y - p3.y);
    }

    function _pointInTriangle(pt, a, b, c) {
        const d1 = _triSign(pt, a, b);
        const d2 = _triSign(pt, b, c);
        const d3 = _triSign(pt, c, a);
        const hasNeg = (d1 < 0) || (d2 < 0) || (d3 < 0);
        const hasPos = (d1 > 0) || (d2 > 0) || (d3 > 0);
        return !(hasNeg && hasPos);
    }

    function _pointInTooltipSafeTriangle(pt, containerItem) {
        const owner = activeInteractiveTooltipOwner;
        if (!owner || !hasSafeTriangleApex || !containerItem) {
            return false;
        }
        const center = owner.mapToItem(containerItem, owner.width * 0.5, owner.height * 0.5);
        // Include Plasma's dialog frame margins (~16px) around ToolTipDelegate.
        const halfW = Math.max(owner.width * 0.5, (activeTooltipWidth + 16) * 0.5);
        const halfH = Math.max(owner.height * 0.5, (activeTooltipHeight + 16) * 0.5);
        const pad = 4;
        let a = safeTriangleApex;
        let b;
        let c;
        switch (dockEdge) {
        case 1: // Top edge -> popup is below container
            a = Qt.point(a.x, a.y - pad);
            b = Qt.point(center.x - halfW, containerItem.height);
            c = Qt.point(center.x + halfW, containerItem.height);
            break;
        case 2: // Left edge -> popup is to the right of container
            a = Qt.point(a.x - pad, a.y);
            b = Qt.point(containerItem.width, center.y - halfH);
            c = Qt.point(containerItem.width, center.y + halfH);
            break;
        case 3: // Right edge -> popup is to the left of container
            a = Qt.point(a.x + pad, a.y);
            b = Qt.point(0, center.y - halfH);
            c = Qt.point(0, center.y + halfH);
            break;
        case 0: // Bottom edge -> popup is above container
        default:
            a = Qt.point(a.x, a.y + pad);
            b = Qt.point(center.x - halfW, 0);
            c = Qt.point(center.x + halfW, 0);
            break;
        }
        return _pointInTriangle(pt, a, b, c);
    }

    // If the pointer stops moving inside the safe triangle (e.g. intentionally resting on a
    // neighbor icon), release the lock after a brief idle pause.
    Timer {
        id: tooltipIdleTimer
        interval: 300
        repeat: false
        onTriggered: root.clearTooltipSwitchLock()
    }

    // Hover-to-raise window / open group when dragging external files over a dock icon
    Timer {
        id: dropHoverTimer
        interval: 500
        repeat: false
        onTriggered: {
            if (root.externalHoverIndex < 0 || root.externalHoverIndex >= tasksModel.count) {
                return;
            }
            const item = dockLayout.itemAtIndex(root.externalHoverIndex);
            if (!item) {
                return;
            }
            if (item.isGroupParent && item.childCount > 1) {
                groupDialog.openForDelegate(item);
            } else if (item.isWindow && item.modelIndex) {
                tasksModel.requestActivate(item.modelIndex);
            }
        }
    }

    // Lazily load PulseAudio stream tracker so systems without plasma-pa degrade cleanly
    Loader {
        id: audioTrackerLoader
        active: Plasmoid.configuration.indicateAudioStreams
        source: "AudioStreamTracker.qml"
    }

    TaskManager.VirtualDesktopInfo {
        id: virtualDesktopInfo
    }

    TaskManager.ActivityInfo {
        id: activityInfo
    }

    TaskManager.TasksModel {
        id: tasksModel
        sortMode: TaskManager.TasksModel.SortManual
        groupMode: TaskManager.TasksModel.GroupApplications
        taskReorderingEnabled: true
        launchInPlace: true
        separateLaunchers: Plasmoid.configuration.separateLaunchers
        filterByScreen: Plasmoid.configuration.showOnlyCurrentScreen
        filterByVirtualDesktop: Plasmoid.configuration.showOnlyCurrentDesktop
        filterByActivity: Plasmoid.configuration.showOnlyCurrentActivity
        virtualDesktop: virtualDesktopInfo.currentDesktop
        activity: activityInfo.currentActivity
        screenGeometry: Plasmoid.screenGeometry
        launcherList: Plasmoid.configuration.launchers

        onLauncherListChanged: {
            Plasmoid.configuration.launchers = launcherList;
        }
    }

    TaskContextMenu {
        id: contextMenu
        tasksModelRef: tasksModel
        virtualDesktopInfoRef: virtualDesktopInfo
        activityInfoRef: activityInfo
        audioTrackerRef: audioTrackerLoader.item
    }

    GroupDialog {
        id: groupDialog
        rootRef: root
        tasksModelRef: tasksModel
        durationFactor: root.effectiveDurationFactor
        hoverOpenDelayMs: Math.max(0, Number(Plasmoid.configuration.groupPopupShowDelayMs ?? 250))
        leaveDismissMs: Math.max(50, Number(Plasmoid.configuration.groupPopupHideDelayMs ?? 280))
    }

    function activateTaskAtIndex(index) {
        if (index < 0 || index >= tasksModel.count) {
            return;
        }

        const modelIndex = tasksModel.makeModelIndex(index);
        const isGroupParent = Boolean(tasksModel.data(modelIndex, TaskManager.AbstractTasksModel.IsGroupParent));
        const childCount = Number(tasksModel.data(modelIndex, TaskManager.AbstractTasksModel.ChildCount) || 0);
        if (isGroupParent && childCount > 1) {
            // Like Plasma's task manager: when the app is in the background, bring back the
            // window used most recently; once one of its windows is active, cycle to the next.
            let activeChild = -1;
            let recentChild = 0;
            let recentTime = -1;
            for (let c = 0; c < childCount; ++c) {
                const childIdx = tasksModel.makeModelIndex(index, c);
                if (tasksModel.data(childIdx, TaskManager.AbstractTasksModel.IsActive)) {
                    activeChild = c;
                    break;
                }
                const last = tasksModel.data(childIdx, TaskManager.AbstractTasksModel.LastActivated);
                const time = last ? new Date(last).getTime() : -1;
                if (time > recentTime) {
                    recentTime = time;
                    recentChild = c;
                }
            }
            const target = activeChild >= 0 ? (activeChild + 1) % childCount : recentChild;
            tasksModel.requestActivate(tasksModel.makeModelIndex(index, target));
            return;
        }

        const isActive = tasksModel.data(modelIndex, TaskManager.AbstractTasksModel.IsActive);
        if (isActive && Plasmoid.configuration.minimizeActiveTaskOnClick) {
            tasksModel.requestToggleMinimized(modelIndex);
        } else {
            tasksModel.requestActivate(modelIndex);
        }
    }

    Connections {
        target: Plasmoid
        function onActivateTaskRequested(index) {
            root.activateTaskAtIndex(index);
        }
        function onScreenGeometryChanged() {
            Plasmoid.screenGeometry = root.Plasmoid.screenGeometry;
        }
        function onSmartLauncherUpdated() {
            root.smartLauncherRevision += 1;
        }
    }

    fullRepresentation: Item {
        id: container

        // Adapt cleanly to the surrounding KDE Plasma panel thickness without trapping it.
        Layout.fillWidth: root.isVertical
        Layout.fillHeight: !root.isVertical
        Layout.preferredWidth: root.isVertical ? -1 : dockLayout.implicitWidth
        Layout.preferredHeight: root.isVertical ? dockLayout.implicitHeight : -1
        Layout.minimumWidth: root.isVertical ? 24 : Math.min(dockLayout.implicitWidth, 64)
        Layout.minimumHeight: root.isVertical ? Math.min(dockLayout.implicitHeight, 64) : 24

        // Report panel geometry so the settings can recommend / set the optimal panel height.
        Binding {
            target: Plasmoid
            property: "dockCrossExtent"
            value: root.isVertical ? container.width : container.height
        }
        Component.onCompleted: Plasmoid.setPanelWindow(container.Window.window)
        Window.onWindowChanged: Plasmoid.setPanelWindow(container.Window.window)

        // PanelView rewrites the window blur when its background hints or edit mode change.
        Connections {
            target: Plasmoid
            function onPanelBackgroundStateChanged() {
                dockLayout.reapplyBlur();
            }
        }
        Connections {
            target: root
            function onInEditModeChanged() {
                dockLayout.reapplyBlur();
            }
        }

        // Dock surface (Glass pill / Plasma theme surface). Shared with the settings previews.
        DockBackground {
            id: dockSurface
            x: dockLayout.pillRect.x
            y: dockLayout.pillRect.y
            width: dockLayout.pillRect.width
            height: dockLayout.pillRect.height
            visible: (root.isCustomGlassPill || root.isPlasmaThemePill) && dockLayout.count > 0 && width > 0 && height > 0
            backgroundMode: root.backgroundMode
            materialIndex: root.effectiveMaterial
            colorMode: Plasmoid.configuration.pillColorMode
            customColor: Plasmoid.configuration.pillCustomColor
            tintOpacity: Plasmoid.configuration.pillOpacity
            cornerRadius: Plasmoid.configuration.pillCornerRadius
            borderStyle: Plasmoid.configuration.pillBorderStyle
            borderWidth: Plasmoid.configuration.pillBorderWidth
            borderOpacity: Plasmoid.configuration.pillBorderOpacity
            shadowEnabled: Plasmoid.configuration.pillShadow
            shadowStrength: Plasmoid.configuration.pillShadowStrength
            highlightStrength: Plasmoid.configuration.glassHighlight
            glassIntensity: Plasmoid.configuration.glassIntensity
            glassThickness: Plasmoid.configuration.glassThickness
            glassFrost: Plasmoid.configuration.glassFrost
            glassDispersion: Plasmoid.configuration.glassDispersion
            // Fluctus Glass draws tint, lens, rim, outline and shadow in the compositor.
            compositorGlass: dockLayout.glassActive
            vertical: root.isVertical
            dockEdge: root.dockEdge
            interactive: Plasmoid.configuration.glassInteractive && !root.effectiveReducedMotion
            pointer: container.lastPointer
            // The physics engine's hover engagement: springs in/out and settles at rest.
            pointerStrength: dockLayout.hoverAlpha
        }

        DockLayoutItem {
            id: dockLayout
            anchors.fill: parent
            model: tasksModel
            edge: root.dockEdge
            reversePrimary: LayoutMirroring.enabled !== Plasmoid.configuration.reverseMode
            autoScaleToPanel: true
            panelIconRatio: Plasmoid.configuration.panelIconRatio
            maxZoomPanelRatio: Plasmoid.configuration.maxZoomPanelRatio
            iconSpacingRatio: Plasmoid.configuration.iconSpacingRatio
            clampToContainer: true
            influenceRadiusIcons: Plasmoid.configuration.influenceRadiusIcons
            magnificationCurve: Plasmoid.configuration.magnificationCurve
            magnificationEnabled: Plasmoid.configuration.magnificationEnabled
            bounceEnabled: Plasmoid.configuration.bounceEnabled
            bounceRatio: Plasmoid.configuration.bounceRatio
            animationSpeed: root.effectiveAnimationSpeed
            reducedMotion: root.effectiveReducedMotion
            // Never override KWindowEffects::enableBlurBehind in Default (Panel Colorizer) or Transparent modes!
            blurEnabled: (root.isCustomGlassPill || root.isPlasmaThemePill)
                && dockSurface.wantsBlur && Plasmoid.configuration.blurEnabled && !root.inEditMode
            blurContrast: dockSurface.compositorContrast?.contrast ?? 1.0
            blurIntensity: dockSurface.compositorContrast?.intensity ?? 1.0
            blurSaturation: dockSurface.compositorContrast?.saturation ?? 1.0
            blurMask: root.isPlasmaThemePill ? dockSurface.themeMask : undefined
            // Fluctus Glass renders every Glass Pill material (the blur region above is its shape).
            glassEnabled: root.isCustomGlassPill && root.fluctusGlass && !root.inEditMode
            glassParameters: dockSurface.glassParameters
            pillCornerRadius: Math.min(Plasmoid.configuration.pillCornerRadius, Math.min(pillRect.width, pillRect.height) * 0.5)
            edgePadding: Plasmoid.configuration.edgePadding
            pillPaddingPrimary: root.backgroundMode === 0 ? 4 : Plasmoid.configuration.pillPaddingPrimary
            pillPaddingCross: root.backgroundMode === 0 ? 0 : Plasmoid.configuration.pillPaddingCross
            topMargin: Plasmoid.configuration.topMargin
            editModeFrozen: root.inEditMode

            onHasAttentionTaskChanged: {
                if (Plasmoid.configuration.unhideOnAttention) {
                    Plasmoid.setNeedsAttention(hasAttentionTask);
                } else {
                    Plasmoid.setNeedsAttention(false);
                }
            }

            delegate: TaskDelegate {
                rootRef: root
                tasksModelRef: tasksModel
                dockLayoutRef: dockLayout
                contextMenuRef: contextMenu
                groupDialogRef: groupDialog
                audioTrackerRef: audioTrackerLoader.item
                showIndexBadge: Plasmoid.metaKeyPressed && Plasmoid.configuration.showShortcutBadgesOnMeta
                minimizeActiveOnClick: Plasmoid.configuration.minimizeActiveTaskOnClick
                enableMipmap: (Plasmoid.configuration.maxZoomPanelRatio / Math.max(0.25, Plasmoid.configuration.panelIconRatio)) > 1.8
                showReflection: Plasmoid.configuration.showReflection
                showTooltips: Plasmoid.configuration.showTooltips
                showWindowPreviews: Plasmoid.configuration.showWindowPreviews
                highlightWindows: Plasmoid.configuration.highlightWindows
                indicateAudioStreams: Plasmoid.configuration.indicateAudioStreams
                dragOffToUnpin: Plasmoid.configuration.dragOffToUnpin
                indicatorStyle: Plasmoid.configuration.indicatorStyle
                indicatorPosition: Plasmoid.configuration.indicatorPosition
                indicatorColorMode: Plasmoid.configuration.indicatorColorMode
                indicatorOutset: (root.isCustomGlassPill || root.isPlasmaThemePill)
                    ? Plasmoid.configuration.pillPaddingCross
                    : Plasmoid.configuration.edgePadding
                smartLauncherRevision: root.smartLauncherRevision
                durationFactor: root.effectiveDurationFactor
                popupShowDelayMs: Math.max(0, Number(Plasmoid.configuration.groupPopupShowDelayMs ?? 250))
            }
        }

        // Visual Drop / Reorder Insertion Indicator
        Rectangle {
            id: dropIndicator
            readonly property rect indRect: root.activeDropIndex >= 0
                ? dockLayout.insertionIndicatorRect(root.activeDropIndex)
                : Qt.rect(0, 0, 0, 0)
            visible: root.activeDropIndex >= 0 && indRect.width > 0 && indRect.height > 0
            x: indRect.x
            y: indRect.y
            width: indRect.width
            height: indRect.height
            radius: Math.min(width, height) * 0.5
            color: Kirigami.Theme.highlightColor
            opacity: 0.9
            z: 50

            Behavior on x { enabled: root.effectiveDurationFactor > 0; NumberAnimation { duration: Math.round(90 * root.effectiveDurationFactor); easing.type: Easing.OutCubic } }
            Behavior on y { enabled: root.effectiveDurationFactor > 0; NumberAnimation { duration: Math.round(90 * root.effectiveDurationFactor); easing.type: Easing.OutCubic } }
        }

        /// Last pointer position over the dock (kept after leaving so effects fade out in place).
        property point lastPointer: Qt.point(width / 2, height / 2)

        // Single passive HoverHandler — never swallowed by child delegates
        HoverHandler {
            id: dockHover
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
            onPointChanged: {
                if (hovered) {
                    const curr = point.position;
                    const owner = root.activeInteractiveTooltipOwner;
                    if (owner) {
                        const local = container.mapToItem(owner, curr.x, curr.y);
                        const insideOwner = local.x >= 0 && local.x <= owner.width
                            && local.y >= 0 && local.y <= owner.height;
                        if (insideOwner) {
                            root.safeTriangleApex = curr;
                            root.hasSafeTriangleApex = true;
                            root.tooltipSwitchLocked = false;
                            tooltipIdleTimer.stop();
                        } else if (root._pointInTooltipSafeTriangle(curr, container)) {
                            root.tooltipSwitchLocked = true;
                            tooltipIdleTimer.restart();
                        } else if (root.tooltipSwitchLocked) {
                            root.clearTooltipSwitchLock();
                        }
                    }
                    dockLayout.updatePointer(curr.x, curr.y);
                    container.lastPointer = curr;
                    root.lastPointer = curr;
                }
            }
            onHoveredChanged: {
                if (!hovered) {
                    dockLayout.clearPointer();
                    if (groupDialog.visible) {
                        groupDialog.notifyDockExited();
                    }
                } else {
                    container.lastPointer = point.position;
                    root.lastPointer = point.position;
                    dockLayout.updatePointer(point.position.x, point.position.y);
                }
            }
        }

        // Forward external drag-and-drop coordinates into C++ pointer entry point.
        // Supports pinning .desktop/app URLs, visual insertion guide, and 500ms hover-to-raise.
        DropArea {
            anchors.fill: parent
            onPositionChanged: function(drag) {
                dockLayout.updatePointer(drag.x, drag.y);
                const idx = dockLayout.restingInsertionIndex(drag.x, drag.y);

                let hasDesktopUrls = false;
                if (drag.hasUrls && drag.urls) {
                    for (let i = 0; i < drag.urls.length; ++i) {
                        const u = String(drag.urls[i]);
                        if (u.startsWith("applications:") || u.endsWith(".desktop")) {
                            hasDesktopUrls = true;
                            break;
                        }
                    }
                }

                root.activeDropIndex = hasDesktopUrls ? idx : -1;

                // For non-launcher files, start 500ms hover-to-raise / open group on the hovered slot
                if (!hasDesktopUrls && tasksModel.count > 0) {
                    const targetSlot = Math.max(0, Math.min(idx, tasksModel.count - 1));
                    if (root.externalHoverIndex !== targetSlot) {
                        root.externalHoverIndex = targetSlot;
                        dropHoverTimer.restart();
                    }
                } else {
                    root.externalHoverIndex = -1;
                    dropHoverTimer.stop();
                }
            }
            onExited: {
                root.activeDropIndex = -1;
                root.externalHoverIndex = -1;
                dropHoverTimer.stop();
                dockLayout.clearPointer();
            }
            onDropped: function(drop) {
                const insertIdx = dockLayout.restingInsertionIndex(drop.x, drop.y);
                root.activeDropIndex = -1;
                root.externalHoverIndex = -1;
                dropHoverTimer.stop();
                dockLayout.clearPointer();
                if (!drop.hasUrls || drop.urls.length === 0) {
                    return;
                }

                let pinnedAny = false;
                const fileUrls = [];
                for (let i = 0; i < drop.urls.length; ++i) {
                    const urlStr = String(drop.urls[i]);
                    if (urlStr.startsWith("applications:") || urlStr.endsWith(".desktop")) {
                        if (tasksModel.requestAddLauncher(drop.urls[i])) {
                            const addedPos = tasksModel.launcherPosition(drop.urls[i]);
                            if (addedPos >= 0 && insertIdx >= 0 && insertIdx < tasksModel.count && addedPos !== insertIdx) {
                                tasksModel.move(addedPos, insertIdx);
                            }
                            pinnedAny = true;
                        }
                    } else {
                        fileUrls.push(drop.urls[i]);
                    }
                }

                if (pinnedAny) {
                    tasksModel.syncLaunchers();
                    drop.acceptProposedAction();
                } else if (fileUrls.length > 0 && insertIdx >= 0 && insertIdx < tasksModel.count) {
                    const targetIdx = tasksModel.makeModelIndex(Math.min(insertIdx, tasksModel.count - 1));
                    tasksModel.requestOpenUrls(targetIdx, fileUrls);
                    drop.acceptProposedAction();
                }
            }
        }
    }
}
