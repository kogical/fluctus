import QtQuick
import QtQuick.Layouts
import QtQuick.Window

import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.iconthemes as KIconThemes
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
    readonly property bool popupLiquidGlassEnabled: isCustomGlassPill && fluctusGlass && Plasmoid.configuration.popupLiquidGlass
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
    property int mprisRevision: 0
    property var popupGlassParameters: ({})
    property int activeDropIndex: -1
    // Drag-to-create (#42): the tile being dragged, whether its app can make a stack, and the tile
    // URLs of the apps pinned exactly once. Set by that tile on drag start, cleared on release.
    property var pinDragSource: null
    property bool pinDragSourceValid: false
    property var validPinUrls: []
    // Drag-to-create: the tile still showing its preview after the drop, until the stack exists.
    property Item stackPreviewTile: null
    property int externalHoverIndex: -1
    // Safe-triangle grace zone (Linear-style) for interactive preview tooltips:
    // while the pointer traverses the triangle from its exit point on the owner icon
    // to the two near corners of the tooltip popup, neighbor icons cannot hijack it.
    property var activeInteractiveTooltipOwner: null
    property real activeTooltipWidth: 0
    property real activeTooltipHeight: 0
    property bool tooltipSwitchLocked: false
    // Shared Plasma tooltip window is open (reported by TaskToolTipDialog).
    property bool dockToolTipShown: false
    property bool dockHovered: false
    property bool pointerInPopupBridge: false
    readonly property bool anyHoverPopupHovered: Boolean(Plasmoid
        && (Plasmoid.tooltipPopupHovered || Plasmoid.popupWindowHovered))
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
        const a = safeTriangleApex;
        let b;
        let c;
        switch (dockEdge) {
        case 1: // Top edge -> popup is below container
            if (pt.y <= a.y) {
                return false;
            }
            b = Qt.point(center.x - halfW, containerItem.height);
            c = Qt.point(center.x + halfW, containerItem.height);
            break;
        case 2: // Left edge -> popup is to the right of container
            if (pt.x <= a.x) {
                return false;
            }
            b = Qt.point(containerItem.width, center.y - halfH);
            c = Qt.point(containerItem.width, center.y + halfH);
            break;
        case 3: // Right edge -> popup is to the left of container
            if (pt.x >= a.x) {
                return false;
            }
            b = Qt.point(0, center.y - halfH);
            c = Qt.point(0, center.y + halfH);
            break;
        case 0: // Bottom edge -> popup is above container
        default:
            if (pt.y >= a.y) {
                return false;
            }
            b = Qt.point(center.x - halfW, 0);
            c = Qt.point(center.x + halfW, 0);
            break;
        }
        return _pointInTriangle(pt, a, b, c);
    }

    function _activePopupOwner() {
        if (taskToolTipDialog.visible && taskToolTipDialog.ownerDelegate) {
            return taskToolTipDialog.ownerDelegate;
        }
        if (groupDialog.visible && groupDialog.ownerDelegate) {
            return groupDialog.ownerDelegate;
        }
        return null;
    }

    function _activePopupHalfExtent() {
        if (taskToolTipDialog.visible) {
            return (isVertical
                ? Math.max(taskToolTipDialog.height, 80)
                : Math.max(taskToolTipDialog.width, 152)) * 0.5;
        }
        if (groupDialog.visible) {
            return (isVertical
                ? Math.max(groupDialog.height, 120)
                : Math.max(groupDialog.width, 200)) * 0.5;
        }
        return 0;
    }

    // Returns true when the pointer is resting/moving inside either:
    //  1) the dock headroom strip directly between the active popup owner icon and its popup, or
    //  2) the dock pill / icon-gap strip between icons
    // so moving arbitrarily slowly between icons or between the dock and popup never hides it.
    function _pointInPopupBridge(pt, containerItem, pillRect) {
        const owner = _activePopupOwner();
        if (!owner || !containerItem) {
            return false;
        }
        const topLeft = owner.mapToItem(containerItem, 0, 0);
        const bottomRight = owner.mapToItem(containerItem, owner.width, owner.height);
        const ownerMinX = Math.min(topLeft.x, bottomRight.x);
        const ownerMaxX = Math.max(topLeft.x, bottomRight.x);
        const ownerMinY = Math.min(topLeft.y, bottomRight.y);
        const ownerMaxY = Math.max(topLeft.y, bottomRight.y);

        if (pillRect && pillRect.width > 0 && pillRect.height > 0) {
            const minX = isVertical ? Math.min(ownerMinX, pillRect.x) : pillRect.x;
            const maxX = isVertical ? Math.max(ownerMaxX, pillRect.x + pillRect.width) : (pillRect.x + pillRect.width);
            const minY = isVertical ? pillRect.y : Math.min(ownerMinY, pillRect.y);
            const maxY = isVertical ? (pillRect.y + pillRect.height) : Math.max(ownerMaxY, pillRect.y + pillRect.height);
            if (pt.x >= minX && pt.x <= maxX && pt.y >= minY && pt.y <= maxY) {
                return true;
            }
        }

        const centerX = (ownerMinX + ownerMaxX) * 0.5;
        const centerY = (ownerMinY + ownerMaxY) * 0.5;
        const halfSpan = Math.max(
            (isVertical ? (ownerMaxY - ownerMinY) : (ownerMaxX - ownerMinX)) * 0.5,
            _activePopupHalfExtent()
        ) + 8;

        switch (dockEdge) {
        case 1: // Top edge -> headroom bridge is below the owner icon
            return pt.y >= ownerMaxY - 4 && Math.abs(pt.x - centerX) <= halfSpan;
        case 2: // Left edge -> headroom bridge is right of the owner icon
            return pt.x >= ownerMaxX - 4 && Math.abs(pt.y - centerY) <= halfSpan;
        case 3: // Right edge -> headroom bridge is left of the owner icon
            return pt.x <= ownerMinX + 4 && Math.abs(pt.y - centerY) <= halfSpan;
        case 0: // Bottom edge -> headroom bridge is above the owner icon
        default:
            return pt.y <= ownerMinY + 4 && Math.abs(pt.x - centerX) <= halfSpan;
        }
    }

    // If the pointer stops moving inside the safe triangle (e.g. intentionally resting on a
    // neighbor icon), release the lock quickly — well before leaveDismissMs expires — so
    // the hover session switches cleanly instead of closing.
    Timer {
        id: tooltipIdleTimer
        interval: 160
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
            const item = root.dockLayoutItem ? root.dockLayoutItem.itemAtIndex(root.externalHoverIndex) : null;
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
        onRowsInserted: Qt.callLater(root.refreshRunningAppIds)
        onRowsRemoved: Qt.callLater(root.refreshRunningAppIds)
        onModelReset: Qt.callLater(root.refreshRunningAppIds)
        onDataChanged: Qt.callLater(root.refreshRunningAppIds)
    }

    // Normalised app ids with an open window, for the running dot of stacks.
    property var runningAppIds: ({})
    function normalizedAppId(id) {
        return String(id || "").trim().toLowerCase().replace(/^applications:/, "").replace(/\.desktop$/, "");
    }
    /// The dock's full menu for an app in a stack's grid: its tile's menu when the app has one
    /// (pinned or running), else a launcher's; plus "Remove from Stack".
    function openStackAppMenu(stackId, storageId, launcherUrl, name, cellItem) {
        const wanted = normalizedAppId(storageId);
        let tile = null;
        for (let row = 0; row < tasksModel.count && !tile; ++row) {
            const index = tasksModel.makeModelIndex(row);
            if (normalizedAppId(tasksModel.data(index, TaskManager.AbstractTasksModel.AppId)) === wanted) {
                tile = dockLayoutItem ? dockLayoutItem.itemAtIndex(row) : null;
            }
        }
        contextMenu.openForDelegate(tile || {
            modelIndex: null, appName: name, appId: storageId, isLauncher: true,
            launcherUrl: launcherUrl, launcherUrlFull: launcherUrl
        }, {
            visualParent: cellItem,
            launch: () => Plasmoid.launchStackApp(stackId, storageId),
            extraSection: {
                header: i18n("Stack"),
                items: [{ text: i18n("Remove from Stack"), icon: "list-remove",
                          callback: () => Plasmoid.removeAppFromStack(stackId, storageId) }]
            }
        });
    }
    readonly property bool contextMenuOpen: contextMenu.isOpen

    function refreshRunningAppIds() {
        const ids = {};
        for (let row = 0; row < tasksModel.count; ++row) {
            const index = tasksModel.makeModelIndex(row);
            if (tasksModel.data(index, TaskManager.AbstractTasksModel.IsWindow)
                    || tasksModel.data(index, TaskManager.AbstractTasksModel.IsGroupParent)) {
                ids[normalizedAppId(tasksModel.data(index, TaskManager.AbstractTasksModel.AppId))] = true;
            }
        }
        runningAppIds = ids;
    }

    MprisModel {
        id: mprisModel
        onRowsInserted: root.mprisRevision += 1
        onRowsRemoved: root.mprisRevision += 1
        onModelReset: root.mprisRevision += 1
    }

    // Actions of a stack tile's menu.
    function stackAction(action, stackId) {
        const info = Plasmoid.stackInfo(stackId);
        if (action === "open") {
            const row = tasksModel.launcherPosition(stackAnchorUrl(stackId));
            taskToolTipDialog.toggleStack(row >= 0 && dockLayoutItem ? dockLayoutItem.itemAtIndex(row) : null);
        } else if (action === "rename") {
            stackRenameWindow.openFor(stackId, info.name || "");
        } else if (action === "icon") {
            stackIconDialog.stackId = stackId;
            stackIconDialog.open();
        }
    }
    function stackAnchorUrl(stackId) {
        for (const entry of tasksModel.launcherList) {
            const newline = entry.startsWith("[") ? entry.indexOf("\n") : -1;
            const url = newline > 0 ? entry.substring(newline + 1) : entry;
            if (Plasmoid.stackIdForLauncher(url) === stackId) {
                return url;
            }
        }
        return "";
    }
    StackRenameWindow {
        id: stackRenameWindow
        editor: Plasmoid.stackEditor
    }
    KIconThemes.IconDialog {
        id: stackIconDialog
        property string stackId: ""
        onAccepted: if (iconName.length > 0) {
            Plasmoid.stackEditor.setStackIcon(stackId, iconName);
        }
    }

    TaskContextMenu {
        id: contextMenu
        tasksModelRef: tasksModel
        virtualDesktopInfoRef: virtualDesktopInfo
        activityInfoRef: activityInfo
        audioTrackerRef: audioTrackerLoader.item
        mprisModelRef: mprisModel
        sectionOrder: Plasmoid.configuration.contextMenuSectionOrder
        stackActionHandler: (action, stackId) => root.stackAction(action, stackId)
        disabledSections: Plasmoid.configuration.contextMenuDisabledSections
        showSectionHeaders: Plasmoid.configuration.contextMenuShowSectionHeaders
    }

    GroupDialog {
        id: groupDialog
        rootRef: root
        tasksModelRef: tasksModel
        durationFactor: root.effectiveDurationFactor
        hoverOpenDelayMs: Math.max(0, Number(Plasmoid.configuration.groupPopupShowDelayMs ?? 250))
        leaveDismissMs: Math.max(50, Number(Plasmoid.configuration.groupPopupHideDelayMs ?? 280))
        slideDurationMs: Math.max(0, Number(Plasmoid.configuration.popupSlideDurationMs ?? 160))
    }

    TaskToolTipDialog {
        id: taskToolTipDialog
        rootRef: root
        tasksModelRef: tasksModel
        mprisModelRef: mprisModel
        groupDialogRef: groupDialog
        mprisRevision: root.mprisRevision
        durationFactor: root.effectiveDurationFactor
        showWindowPreviews: Plasmoid.configuration.showWindowPreviews
        highlightWindows: Plasmoid.configuration.highlightWindows
        hoverOpenDelayMs: Math.max(0, Number(Plasmoid.configuration.groupPopupShowDelayMs ?? 250))
        leaveDismissMs: Math.max(50, Number(Plasmoid.configuration.groupPopupHideDelayMs ?? 280))
        slideDurationMs: Math.max(0, Number(Plasmoid.configuration.popupSlideDurationMs ?? 160))
        morphEnabled: Boolean(Plasmoid.configuration.popupMorphEnabled ?? true)
        morphDurationMs: Math.max(0, Number(Plasmoid.configuration.popupMorphDurationMs ?? 220))
        // A stack opens inside this tooltip: its grid replaces the name tip.
        stackOpenOnHover: Boolean(Plasmoid.configuration.stackOpenOnHover ?? false)
        stackOpenAnimation: Number(Plasmoid.configuration.stackOpenAnimation ?? 0)
        stackDigitHints: Boolean(Plasmoid.configuration.stackDigitHints ?? true)
        stackOpenDurationMs: Number(Plasmoid.configuration.stackOpenDurationMs ?? 260)
        stackIconSize: Number(Plasmoid.configuration.stackIconSize ?? 2)
        stackColumns: Number(Plasmoid.configuration.stackColumns ?? 0)
    }

    // ── Dropping apps onto a stack tile ─────────────────────────────────────────────────────
    // The stack delegate a drag is hovering over (null otherwise) and the action it would be
    // answered with. Hit-tested against resting coordinates, so magnification never moves it.
    // The layout item, published by fullRepresentation (its id is not in scope at root level).
    property var dockLayoutItem: null
    property var stackDropTarget: null
    property int stackDropAction: Qt.IgnoreAction

    function stackItemAt(x, y) {
        if (!dockLayoutItem) {
            return null;
        }
        const slot = dockLayoutItem.restingSlotAt(x, y);
        if (slot < 0) {
            return null;
        }
        const item = dockLayoutItem.itemAtIndex(slot);
        return item && item.stackKnown ? item : null;
    }

    function stackDropOffer(drag) {
        const taskFormat = "text/x-orgkdeplasmataskmanager_taskurl";
        const formats = Array.from(drag.formats ?? []);
        const taskUrls = [];
        if (!drag.hasUrls && formats.includes(taskFormat)) {
            String(drag.getDataAsString(taskFormat)).split("\n").forEach(line => taskUrls.push(line));
        }
        return {
            urls: drag.hasUrls ? Array.from(drag.urls) : [],
            supported: drag.supportedActions,
            formats: formats,
            taskUrls: taskUrls
        };
    }

    function setStackDropTarget(item, drag) {
        if (item === stackDropTarget) {
            return;
        }
        if (stackDropTarget) {
            stackDropTarget.stackDropActive = false;
        }
        stackDropTarget = item;
        stackDropAction = Qt.IgnoreAction;
        if (item) {
            // Judged once when the pointer arrives, not on every move: reading another
            // program's drag data can stall.
            const offer = stackDropOffer(drag);
            const verdict = Plasmoid.stackDropVerdict(item.stackId, offer.urls, offer.supported, offer.formats, offer.taskUrls);
            stackDropAction = verdict.action;
            // Always breathe over a stack: a duplicate is refused on release (red shake), not
            // by looking undroppable while hovering.
            item.stackDropActive = true;
        }
    }

    function activateTaskAtIndex(index) {
        if (index < 0 || index >= tasksModel.count) {
            return;
        }

        const modelIndex = tasksModel.makeModelIndex(index);
        const slotStackId = Plasmoid.stackIdForLauncher(
            tasksModel.data(modelIndex, TaskManager.AbstractTasksModel.LauncherUrlWithoutIcon));
        if (slotStackId.length > 0) {
            // A stack anchor is never launched: it opens the stack's grid instead.
            taskToolTipDialog.toggleStackFromKeyboard(dockLayoutItem ? dockLayoutItem.itemAtIndex(index) : null);
            return;
        }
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
        // The Stacks settings page creates and deletes stacks in C++ but pins and unpins through
        // TasksModel, so a live drag cannot race it. (The only direct write of `launchers` is the
        // one-off path rewrite in FluctusApplet::initStacks, before TasksModel exists.)
        function onStackPinRequested(anchorUrl) {
            tasksModel.requestAddLauncher(anchorUrl);
        }
        function onStackUnpinRequested(stackId) {
            root.unpinStackAnchors(stackId);
        }
    }

    // Removes every pinned launcher that is the anchor of this stack, in every activity. It walks
    // the stored launcher list, not the model rows: with "only this activity" on, pins of other
    // activities are not rows.
    function unpinStackAnchors(stackId) {
        const anchors = [];
        for (const entry of tasksModel.launcherList) {
            // An entry may start with "[activity,...]\n" (same rule as StackAnchors::activityPrefixLength).
            const newline = entry.startsWith("[") ? entry.indexOf("\n") : -1;
            const url = newline > 0 ? entry.substring(newline + 1) : entry;
            if (Plasmoid.stackIdForLauncher(url) === stackId && anchors.indexOf(url) < 0) {
                anchors.push(url);
            }
        }
        // Collected first: removing a pin changes the rows being walked.
        for (const url of anchors) {
            tasksModel.requestRemoveLauncher(url);
        }
    }

    // Drag-to-create (#42): makes a stack of `targetUrl` then `draggedUrl` (two pinned launcher
    // URLs) and puts its anchor in the target's place, in the target's activities. A pin of the
    // dragged app on other activities goes too. Call it through Qt.callLater, never from inside
    // the dragged delegate: removing the dragged pin destroys that delegate.
    function createStackFromDrag(targetUrl, draggedUrl) {
        makeStackFromDrag(targetUrl, draggedUrl);
        // The preview tile is now the stack (its own tile hides this), or fades back to its app:
        // when that was refused, or when the app is running and keeps a tile of its own.
        if (root.stackPreviewTile) {
            root.stackPreviewTile.appStackDropActive = false;
            root.stackPreviewTile = null;
        }
    }

    function makeStackFromDrag(targetUrl, draggedUrl) {
        const launchers = Array.from(tasksModel.launcherList); // a copy: launcherList is a live view
        // The tiles report resolved URLs; the list stores pins as they were pinned (for example
        // preferred://browser). Find the stored pin behind each tile.
        const targetPin = Plasmoid.pinEntryFor(launchers, targetUrl);
        const draggedPin = Plasmoid.pinEntryFor(launchers, draggedUrl);
        // Ask before creating, so a refusal leaves no stack behind.
        if (targetPin.length === 0 || draggedPin.length === 0
                || Plasmoid.launchersWithStackPin(launchers, targetPin, draggedPin, "x-probe:").length === 0) {
            console.warn("Fluctus: drag-to-create refused:", draggedUrl, "onto", targetUrl,
                         "(each must be pinned exactly once)");
            root.shakeLauncherTile(draggedUrl);
            return;
        }
        const created = Plasmoid.createStackFromLaunchers(targetUrl, draggedUrl, i18n("New Stack"));
        if (!created.stackId) {
            root.shakeLauncherTile(draggedUrl);
            return; // FluctusApplet logged why; nothing was created.
        }
        // One pin at a time through TasksModel, like the rest of the dock: writing the whole list
        // makes TasksModel insert every launcher again, which reorders the dock around running apps.
        // The stack is pinned first, in the target's activities, so if that is refused no pin has
        // changed yet.
        const anchorUrl = created.anchorUrl.toString();
        // The tile's URL: launcherActivities only matches resolved URLs, not preferred:// pins.
        const activities = tasksModel.launcherActivities(targetUrl);
        // The target's tile becomes the stack's, so the preview turns into it without a jump. Asked
        // for before the first change, so the tiles only catch up once every pin is swapped.
        if (root.dockLayoutItem) {
            root.dockLayoutItem.handOverTile(targetUrl, anchorUrl);
        }
        let pinned = false;
        if (activities.length === 0) {
            pinned = tasksModel.requestAddLauncher(anchorUrl);
        } else {
            for (const activity of activities) {
                pinned = tasksModel.requestAddLauncherToActivity(anchorUrl, activity) || pinned;
            }
        }
        if (!pinned) {
            Plasmoid.stackEditor.deleteStack(created.stackId);
            console.warn("Fluctus: drag-to-create: the new stack could not be pinned, so it was deleted:",
                         draggedUrl, "onto", targetUrl);
            root.shakeLauncherTile(draggedUrl);
            return;
        }
        const anchorRow = root.launcherRow(anchorUrl);
        const targetRow = root.launcherRow(targetUrl);
        if (anchorRow >= 0 && targetRow >= 0 && anchorRow !== targetRow) {
            tasksModel.move(anchorRow, targetRow);
        }
        // Save the move now: with separate launchers on, each removal sorts by the saved list.
        tasksModel.syncLaunchers();
        tasksModel.requestRemoveLauncher(draggedPin);
        tasksModel.requestRemoveLauncher(targetPin);
        tasksModel.syncLaunchers();
        console.info("Fluctus: drag-to-create made stack", created.stackId, "from", draggedUrl, "onto", targetUrl);
        root.settleStackTile(anchorUrl);
        stackRenameWindow.openFor(created.stackId, i18n("New Stack"));
    }

    // The model row whose launcher URL is `url` (as tiles report it), or -1.
    function launcherRow(url) {
        for (let row = 0; row < tasksModel.count; ++row) {
            if (tasksModel.data(tasksModel.makeModelIndex(row),
                                TaskManager.AbstractTasksModel.LauncherUrlWithoutIcon).toString() === url) {
                return row;
            }
        }
        return -1;
    }

    // The dock tile whose launcher URL is `url` (as tiles report it), or null.
    function launcherTile(url) {
        const layout = root.dockLayoutItem;
        for (let row = 0; layout && row < tasksModel.count; ++row) {
            const tile = layout.itemAtIndex(row);
            if (tile && tile.launcherUrl.toString() === url) {
                return tile;
            }
        }
        return null;
    }

    // Drag-to-create: the new stack's tile only exists once DockLayoutItem has caught up with the
    // model, after this call has returned, so look for it a few times and settle it then.
    Timer {
        id: stackSettleTimer
        property string anchorUrl: ""
        property int tries: 0
        interval: 50
        repeat: true
        onTriggered: {
            const tile = root.launcherTile(anchorUrl);
            if (tile && tile.isStack) {
                tile.playStackSettle();
                stop();
            } else if (++tries >= 10) {
                stop();
            }
        }
    }

    function settleStackTile(anchorUrl) {
        stackSettleTimer.anchorUrl = anchorUrl;
        stackSettleTimer.tries = 0;
        stackSettleTimer.restart();
    }

    // Drag-to-create: a refusal shakes the dragged app's tile.
    function shakeLauncherTile(url) {
        const tile = root.launcherTile(url);
        if (tile) {
            tile.playRefuseShake();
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
        Binding {
            target: root
            property: "popupGlassParameters"
            value: dockSurface.glassParameters
        }
        // `Window.window` is undefined while the applet is torn down; pass null, not undefined, so
        // the call still matches setPanelWindow(QObject*).
        Component.onCompleted: Plasmoid.setPanelWindow(container.Window.window ?? null)
        Window.onWindowChanged: Plasmoid.setPanelWindow(container.Window.window ?? null)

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
        Connections {
            target: contextMenu
            function onIsOpenChanged() {
                if (!contextMenu.isOpen && !dockHover.hovered && !root.anyHoverPopupHovered) {
                    dockLayout.clearPointer();
                }
            }
        }
        Connections {
            target: root
            function onAnyHoverPopupHoveredChanged() {
                if (root.anyHoverPopupHovered) {
                    pointerRelaxTimer.stop();
                } else if (!dockHover.hovered && !contextMenu.isOpen) {
                    pointerRelaxTimer.restart();
                }
            }
        }
        Connections {
            target: taskToolTipDialog
            function onVisibleChanged() {
                if (!taskToolTipDialog.visible) {
                    if (!groupDialog.visible) {
                        root.pointerInPopupBridge = false;
                    }
                    if (!dockHover.hovered && !root.anyHoverPopupHovered && !contextMenu.isOpen) {
                        dockLayout.clearPointer();
                    }
                }
            }
        }
        Connections {
            target: groupDialog
            function onVisibleChanged() {
                if (!groupDialog.visible) {
                    if (!taskToolTipDialog.visible) {
                        root.pointerInPopupBridge = false;
                    }
                    if (!dockHover.hovered && !root.anyHoverPopupHovered && !contextMenu.isOpen) {
                        dockLayout.clearPointer();
                    }
                }
            }
        }

        // Brief grace timer when leaving the dock while a hover popup is open so moving from
        // the dock into the popup (where Leave precedes Enter by a tick) never drops magnification.
        Timer {
            id: pointerRelaxTimer
            interval: 120
            repeat: false
            onTriggered: {
                if (!dockHover.hovered && !root.anyHoverPopupHovered && !contextMenu.isOpen) {
                    dockLayout.clearPointer();
                }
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
            // `dockLayout` is only in scope inside fullRepresentation; root-level code
            // (stack drops, shortcuts, the hover timer) reaches it through `root.dockLayoutItem`.
            Component.onCompleted: root.dockLayoutItem = dockLayout
            Component.onDestruction: if (root.dockLayoutItem === dockLayout) root.dockLayoutItem = null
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
            popupMenuOpen: contextMenu.isOpen

            onPopupPointerMoved: function(x, y) {
                container.lastPointer = Qt.point(x, y);
                root.lastPointer = Qt.point(x, y);
            }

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
                tooltipDialogRef: taskToolTipDialog
                groupDialogRef: groupDialog
                audioTrackerRef: audioTrackerLoader.item
                mprisModelRef: mprisModel
                mprisRevision: root.mprisRevision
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
                    const prev = root.lastPointer;
                    const dx = curr.x - prev.x;
                    const dy = curr.y - prev.y;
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
                        } else {
                            // Only hold the safe-triangle lock while moving toward the popup edge;
                            // sweeping horizontally/vertically along the dock switches icons immediately.
                            let movingTowardPopup = false;
                            switch (root.dockEdge) {
                            case 1: // Top -> popup is below
                                movingTowardPopup = dy > 0.5 && Math.abs(dy) >= Math.abs(dx) * 0.45;
                                break;
                            case 2: // Left -> popup is right
                                movingTowardPopup = dx > 0.5 && Math.abs(dx) >= Math.abs(dy) * 0.45;
                                break;
                            case 3: // Right -> popup is left
                                movingTowardPopup = dx < -0.5 && Math.abs(dx) >= Math.abs(dy) * 0.45;
                                break;
                            case 0: // Bottom -> popup is above
                            default:
                                movingTowardPopup = dy < -0.5 && Math.abs(dy) >= Math.abs(dx) * 0.45;
                                break;
                            }
                            if (movingTowardPopup && root._pointInTooltipSafeTriangle(curr, container)) {
                                root.tooltipSwitchLocked = true;
                                tooltipIdleTimer.restart();
                            } else if (root.tooltipSwitchLocked) {
                                root.clearTooltipSwitchLock();
                            }
                        }
                    }
                    root.pointerInPopupBridge = root._pointInPopupBridge(curr, container, dockLayout.pillRect);
                    dockLayout.updatePointer(curr.x, curr.y);
                    container.lastPointer = curr;
                    root.lastPointer = curr;
                }
            }
            onHoveredChanged: {
                root.dockHovered = hovered;
                if (!hovered) {
                    root.pointerInPopupBridge = false;
                    if (groupDialog.visible) {
                        groupDialog.notifyDockExited();
                    }
                    if (taskToolTipDialog.visible) {
                        taskToolTipDialog.notifyDockExited();
                    }
                    // Keep dock amplification engaged while hovering a context menu, tooltip,
                    // or group popup (or during the brief crossing from dock into popup).
                    if (contextMenu.isOpen || root.anyHoverPopupHovered) {
                        pointerRelaxTimer.stop();
                    } else if (taskToolTipDialog.visible || groupDialog.visible) {
                        pointerRelaxTimer.restart();
                    } else {
                        dockLayout.clearPointer();
                    }
                } else {
                    pointerRelaxTimer.stop();
                    container.lastPointer = point.position;
                    root.lastPointer = point.position;
                    root.pointerInPopupBridge = root._pointInPopupBridge(point.position, container, dockLayout.pillRect);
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

                // Over a stack tile: the drag is a drop into that stack, never a pin or an
                // insertion. Answer with the action the policy chose (never the proposed one).
                const overStack = root.stackItemAt(drag.x, drag.y);
                root.setStackDropTarget(overStack, drag);
                if (overStack) {
                    drag.accept(root.stackDropAction);
                    root.activeDropIndex = -1;
                    root.externalHoverIndex = -1;
                    dropHoverTimer.stop();
                    return;
                }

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
                root.setStackDropTarget(null, null);
                root.activeDropIndex = -1;
                root.externalHoverIndex = -1;
                dropHoverTimer.stop();
                dockLayout.clearPointer();
            }
            onDropped: function(drop) {
                const stackItem = root.stackItemAt(drop.x, drop.y);
                root.setStackDropTarget(null, null);
                root.activeDropIndex = -1;
                root.externalHoverIndex = -1;
                dropHoverTimer.stop();
                dockLayout.clearPointer();
                if (stackItem) {
                    // Only the stack's app list changes; the policy decides the action, so a
                    // source is never told "moved" for a file it could then delete.
                    const offer = root.stackDropOffer(drop);
                    const result = Plasmoid.addAppsToStack(stackItem.stackId, offer.urls, offer.supported,
                                                           offer.formats, offer.taskUrls);
                    if (result.added.length > 0) {
                        drop.accept(result.action);
                        stackItem.playStackBounce();
                    } else {
                        drop.accept(Qt.IgnoreAction);
                        stackItem.playStackShake();
                    }
                    return;
                }
                const insertIdx = dockLayout.restingInsertionIndex(drop.x, drop.y);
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
                    // Files on a stack are handled by the stack drop above; never open them with
                    // the anchor here.
                    const dropTarget = dockLayout.itemAtIndex(Math.min(insertIdx, tasksModel.count - 1));
                    if (dropTarget && dropTarget.isStack) {
                        return;
                    }
                    const targetIdx = tasksModel.makeModelIndex(Math.min(insertIdx, tasksModel.count - 1));
                    tasksModel.requestOpenUrls(targetIdx, fileUrls);
                    drop.acceptProposedAction();
                }
            }
        }
    }
}
