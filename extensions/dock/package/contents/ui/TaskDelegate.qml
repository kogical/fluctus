import QtQuick
import QtQuick.Shapes
import org.kde.kirigami as Kirigami
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasmoid
import "DragToCreate.mjs" as DragToCreate

// Invariant: NEVER bind x, y, width, height, or scale here.
// DockLayoutItem owns delegate geometry and drives position + scale directly from C++.
Item {
    id: delegateRoot

    // Properties populated and kept in sync by C++ DockLayoutItem
    property int taskIndex: -1
    property var modelIndex
    property string displayTitle: ""
    property string appName: ""
    property string genericName: ""
    property int appPid: 0
    property var decorationIcon
    property bool isActive: false
    property bool isLauncher: false
    property bool isWindow: false
    property bool isStartup: false
    property bool isDemandingAttention: false
    property bool isMinimized: false
    property bool isMaximized: false
    property bool isFullScreen: false
    property bool isKeepAbove: false
    property bool isKeepBelow: false
    property bool isClosable: true
    property bool isMinimizable: true
    property bool isMaximizable: true
    property bool isMovable: true
    property bool isResizable: true
    property bool isFullScreenable: true
    property bool isOnAllVirtualDesktops: false
    property var virtualDesktops: []
    property var activities: []
    property var winIdList: []
    property bool isGroupParent: false
    property int childCount: 0
    property string appId: ""
    property url launcherUrl
    property url launcherUrlFull
    property int dockEdge: 0
    property real delegateLogicalSize: 87
    property real slotScale: 1.0
    property real bounceOffset: 0.0

    // Properties passed from main.qml
    property var rootRef
    property var tasksModelRef
    property var dockLayoutRef
    property var contextMenuRef
    property var tooltipDialogRef
    property var groupDialogRef
    property var audioTrackerRef
    property var mprisModelRef
    property int mprisRevision: 0
    property bool showIndexBadge: false
    property bool minimizeActiveOnClick: true
    property bool enableMipmap: false
    property bool showReflection: false
    property bool showTooltips: true
    // A stack set to open on hover does so even with tooltips off.
    readonly property bool hoverOpensTooltip: showTooltips
        || (isStack && stackOption("openOnHover", Plasmoid.configuration.stackOpenOnHover ? 1 : 0) === 1)
    property bool showWindowPreviews: true
    property bool highlightWindows: true
    property bool indicateAudioStreams: true
    property bool dragOffToUnpin: true
    property int indicatorStyle: 0
    property int indicatorPosition: 0
    // 0: Theme (accent when active), 1: Monochrome, 2: Accent
    property int indicatorColorMode: 0
    // Logical px of free space between the resting icon and the dock's outer edge
    property real indicatorOutset: 0
    property int smartLauncherRevision: 0
    property real durationFactor: 1.0
    property int popupShowDelayMs: 250

    readonly property bool isHorizontalDock: dockEdge === 0 || dockEdge === 1
    readonly property int iconMargin: delegateRoot.delegateLogicalSize >= 48 ? 2 : 1
    readonly property real effectiveBaseSize: dockLayoutRef
        ? Math.max(16, dockLayoutRef.effectiveBaseIconSize)
        : Math.max(16, delegateRoot.delegateLogicalSize)
    readonly property real restingScale: Math.max(0.01, effectiveBaseSize / Math.max(1, delegateRoot.delegateLogicalSize))
    readonly property int restingIconSize: Math.max(16, Math.round(effectiveBaseSize) - 2 * iconMargin)
    readonly property bool isMagnifying: delegateRoot.slotScale > 1.001
    readonly property bool isPinned: launcherUrl.toString().length > 0 && tasksModelRef
        ? tasksModelRef.launcherPosition(launcherUrl) >= 0
        : false

    // Stacks: a pinned anchor .desktop under the Fluctus stacks dir. The lookup is a pure C++
    // function (it never writes); a missing anchor only queues a deferred heal.
    readonly property string stackId: {
        if (!Plasmoid || typeof Plasmoid.stackIdForLauncher !== "function" || launcherUrl.toString().length === 0) {
            return "";
        }
        return Plasmoid.stackIdForLauncher(delegateRoot.launcherUrl);
    }
    readonly property bool isStack: stackId.length > 0
    // A stack anchor whose id is not in THIS dock's config (e.g. a pin copied from another dock)
    // stays a pin, swallows clicks and drops, but opens nothing and shows no stack contents.
    readonly property bool stackKnown: {
        // ownsStack() is a plain invokable: re-run when this dock's stacks change.
        void(Plasmoid.stacksRevision);
        return isStack && Plasmoid.ownsStack(stackId);
    }
    // The tile replaces the anchor's own icon once the stack has apps to show.
    readonly property bool showStackTile: isStack && stackPreviewIcons.length > 0
    // The icon every tile layer draws. An EMPTY stack takes its icon from the stack's own data
    // (re-run on stacksRevision) instead of TasksModel's cached anchor decoration, which goes
    // stale after "Choose icon...".
    readonly property var tileIcon: {
        if (isStack && stackKnown) {
            void(Plasmoid.stacksRevision);
            const info = Plasmoid.stackInfo(stackId);
            if (info && info.apps && info.apps.length === 0 && info.icon && info.icon.length > 0) {
                return info.icon;
            }
        }
        return decorationIcon;
    }
    // Drag feedback on the tile (set by the dock while a droppable drag hovers over it).
    property bool stackDropActive: false
    // Drag-to-create (#42): set by a dragged pin while it is ready to make a stack with this app.
    property bool appStackDropActive: false
    // The icons of the stack it would make (this app, then the dragged one), set with it.
    property var appStackPreviewIcons: []
    // Drag-to-create animations play only while animations are on (none with reduced motion).
    readonly property bool appStackAnimate: stackTile.animate && durationFactor > 0
    // How far the preview has faded in: 0 the plain icon, 1 the stack. It fades in once, holds
    // still while the drag rests here, and fades out once when the drag leaves.
    property real appStackReveal: appStackDropActive ? 1 : 0
    readonly property var appStackMotion: DragToCreate.previewMotion(appStackReveal)
    Behavior on appStackReveal {
        enabled: delegateRoot.appStackAnimate
        NumberAnimation {
            duration: delegateRoot.appStackDropActive ? stackTile.longMs : stackTile.shortMs
            easing.type: Easing.InOutSine
        }
    }
    // The preview's icons stay until it has faded out.
    onAppStackRevealChanged: if (appStackReveal === 0 && !appStackDropActive) {
        appStackPreviewIcons = [];
    }
    // Tiles that cannot take the pin drag in progress dim (drag-to-create).
    readonly property bool dragDimmed: rootRef ? DragToCreate.dimsDuringDrag({
        enabled: Plasmoid.configuration.stackDragToCreate === true,
        dragging: rootRef.pinDragSource !== null,
        draggedIsValidPin: rootRef.pinDragSourceValid,
        isSelf: rootRef.pinDragSource === delegateRoot,
        isStack: delegateRoot.isStack,
        isValidPin: rootRef.validPinUrls.indexOf(delegateRoot.launcherUrl.toString()) >= 0
    }) : false
    // A refused drag-to-create: a side-to-side shake of the icon, like a stack's refusal.
    function playRefuseShake() {
        if (delegateRoot.appStackAnimate) {
            refuseShake.restart();
        }
    }
    SequentialAnimation {
        id: refuseShake
        readonly property int step: Math.max(1, Math.round(stackTile.shortMs / 2))
        NumberAnimation { target: refuseNudge; property: "x"; to: -7; duration: refuseShake.step }
        NumberAnimation { target: refuseNudge; property: "x"; to: 7; duration: refuseShake.step }
        NumberAnimation { target: refuseNudge; property: "x"; to: -5; duration: refuseShake.step }
        NumberAnimation { target: refuseNudge; property: "x"; to: 5; duration: refuseShake.step }
        NumberAnimation { target: refuseNudge; property: "x"; to: -2; duration: refuseShake.step }
        NumberAnimation { target: refuseNudge; property: "x"; to: 0; duration: refuseShake.step }
    }
    function playStackBounce() {
        stackTile.bounce();
    }
    function playStackSettle() {
        stackTile.settle();
    }
    function playStackShake() {
        stackTile.shake();
    }
    readonly property var stackPreviewIcons: {
        if (!isStack) {
            return [];
        }
        // Re-run when the service database changes (a lookup that failed early is retried).
        void(Plasmoid.appServicesRevision);
        void(Plasmoid.stacksRevision); // and when the stack's apps change
        const info = Plasmoid.stackInfo(stackId);
        const apps = info && info.apps ? info.apps : [];
        const icons = [];
        for (let i = 0; i < apps.length && icons.length < 4; ++i) {
            // Unresolved ids come back as a placeholder icon, so the grid keeps its count.
            // A QIcon from the platform theme, like the dock's own icons (a bare name only
            // finds icons that hicolor has).
            const icon = Plasmoid.stackAppIconFor(apps[i]);
            if (icon) {
                icons.push(icon);
            }
        }
        return icons;
    }

    // Name and app count for the stack's hover tooltip (TaskToolTipDialog, name-only mode).
    readonly property var stackTooltipInfo: {
        void(Plasmoid.stacksRevision);
        return stackKnown ? Plasmoid.stackInfo(stackId) : null;
    }
    readonly property var stackOptions: stackTooltipInfo && stackTooltipInfo.options ? stackTooltipInfo.options : ({})
    /// This stack's own value of a stack setting, or `fallback` (the dock's) when it has none.
    function stackOption(name, fallback) {
        const value = stackOptions[name];
        return value !== undefined && value >= 0 ? value : fallback;
    }
    // Any of the stack's apps has a window open (the running dot under the tile).
    readonly property bool stackHasRunningApp: {
        if (!stackKnown || !rootRef || stackOption("runningDot", Plasmoid.configuration.stackRunningDot ? 1 : 0) !== 1) {
            return false;
        }
        const running = rootRef.runningAppIds;
        const apps = stackTooltipInfo && stackTooltipInfo.apps ? stackTooltipInfo.apps : [];
        return apps.some(id => running[rootRef.normalizedAppId(id)] === true);
    }
    readonly property string stackTooltipTitle: stackTooltipInfo && stackTooltipInfo.name ? stackTooltipInfo.name : ""
    readonly property string stackTooltipSubtitle: {
        const count = stackTooltipInfo && stackTooltipInfo.apps ? stackTooltipInfo.apps.length : 0;
        return i18np("%1 app", "%1 apps", count);
    }

    // SmartLauncher live badge / progress state from C++ singleton
    readonly property var smartState: {
        void(smartLauncherRevision);
        if (!Plasmoid || typeof Plasmoid.smartLauncherState !== "function") {
            return {};
        }
        return Plasmoid.smartLauncherState(delegateRoot.appId, delegateRoot.launcherUrl);
    }
    readonly property bool smartCountVisible: Boolean(smartState && smartState.countVisible && smartState.count > 0)
    readonly property int smartCount: smartState && smartState.count ? smartState.count : 0
    readonly property bool smartProgressVisible: Boolean(smartState && smartState.progressVisible)
    readonly property real smartProgress: smartState && smartState.progress ? smartState.progress : 0.0

    // PulseAudio stream state from AudioStreamTracker
    readonly property var audioState: {
        if (!indicateAudioStreams || !audioTrackerRef || (!isWindow && !isGroupParent)) {
            return { hasAudio: false, playing: false, muted: false };
        }
        void(audioTrackerRef.revision);
        return audioTrackerRef.audioStateForTask(delegateRoot.appPid, delegateRoot.appName, delegateRoot.appId);
    }
    readonly property bool hasAudioStream: Boolean(audioState && audioState.hasAudio)
    readonly property bool isAudioMuted: Boolean(audioState && audioState.muted)

    // Optional macOS-style subtle icon reflection (bottom edge only)
    Item {
        id: reflectionHolder
        visible: delegateRoot.showReflection && delegateRoot.dockEdge === 0
        anchors.left: iconHolder.left
        anchors.right: iconHolder.right
        anchors.top: iconHolder.bottom
        height: iconHolder.height * 0.38
        clip: true
        opacity: 0.24

        Kirigami.Icon {
            width: iconHolder.width
            height: iconHolder.height
            source: delegateRoot.tileIcon
            roundToIconSize: false
            smooth: true
            transform: Scale {
                origin.y: iconHolder.height * 0.5
                yScale: -1
            }
        }
    }

    Item {
        id: iconHolder
        anchors.fill: parent
        anchors.margins: delegateRoot.iconMargin
        opacity: delegateRoot.dragDimmed ? DragToCreate.DimOpacity
            : (mouseArea.draggedOutsideToUnpin ? 0.32 : (mouseArea.isDragging ? 0.72 : 1.0))
        transform: Translate { id: refuseNudge }

        Behavior on opacity { enabled: delegateRoot.durationFactor > 0; NumberAnimation { duration: Math.round(110 * delegateRoot.durationFactor) } }

        // Crisp 1:1 resting icon: Lanczos-3 downsampled from high-resolution QIcon/SVG artwork
        // directly to the exact physical resting size, counter-scaling delegateRoot's restingScale
        // so the combined GPU transform is identically 1.0 with nearest-texel 1:1 sampling.
        DockIconItem {
            id: restingIcon
            visible: !delegateRoot.isMagnifying && !delegateRoot.showStackTile
            opacity: delegateRoot.appStackMotion.iconOpacity
            transform: Scale {
                origin.x: restingIcon.width * DragToCreate.PreviewIconOrigin
                origin.y: restingIcon.height * DragToCreate.PreviewIconOrigin
                xScale: delegateRoot.appStackMotion.iconScale
                yScale: delegateRoot.appStackMotion.iconScale
            }
            width: delegateRoot.restingIconSize
            height: delegateRoot.restingIconSize
            transformOrigin: Item.TopLeft
            scale: 1.0 / delegateRoot.restingScale
            x: delegateRoot.dockEdge === 3
                ? (delegateRoot.width - (delegateRoot.iconMargin + width) / delegateRoot.restingScale) - delegateRoot.iconMargin
                : (delegateRoot.iconMargin / delegateRoot.restingScale) - delegateRoot.iconMargin
            y: delegateRoot.dockEdge === 0
                ? (delegateRoot.height - (delegateRoot.iconMargin + height) / delegateRoot.restingScale) - delegateRoot.iconMargin
                : (delegateRoot.iconMargin / delegateRoot.restingScale) - delegateRoot.iconMargin
            source: delegateRoot.tileIcon
            active: mouseArea.containsMouse
            // Nearest-texel sampling is only exact at 1:1; the drag-to-create preview scales this icon.
            exactPixelSampling: delegateRoot.appStackReveal === 0
        }

        // Full-resolution magnified icon shown while hovering/zooming (Lanczos-3 at peak zoom).
        DockIconItem {
            id: zoomIcon
            visible: delegateRoot.isMagnifying && !delegateRoot.showStackTile
            opacity: delegateRoot.appStackMotion.iconOpacity
            transform: Scale {
                origin.x: zoomIcon.width * DragToCreate.PreviewIconOrigin
                origin.y: zoomIcon.height * DragToCreate.PreviewIconOrigin
                xScale: delegateRoot.appStackMotion.iconScale
                yScale: delegateRoot.appStackMotion.iconScale
            }
            anchors.fill: parent
            source: delegateRoot.tileIcon
            active: mouseArea.containsMouse
            exactPixelSampling: false
        }

        // Stack tile: a plain child item; nothing here touches the delegate's own
        // x/y/width/height/scale. At rest it takes exactly the regular icon's box (restingIcon),
        // and while magnifying the zoom icon's box (the whole icon area), so it is always the
        // same size as the app icons next to it.
        StackTile {
            id: stackTile
            // A stack, or the stack a dragged pin would make with this app (drag-to-create).
            visible: delegateRoot.showStackTile || delegateRoot.appStackReveal > 0
            opacity: delegateRoot.showStackTile ? 1 : delegateRoot.appStackMotion.stackOpacity
            x: delegateRoot.isMagnifying ? 0 : restingIcon.x
            y: delegateRoot.isMagnifying ? 0 : restingIcon.y
            width: delegateRoot.isMagnifying ? iconHolder.width : restingIcon.width * restingIcon.scale
            height: delegateRoot.isMagnifying ? iconHolder.height : restingIcon.height * restingIcon.scale
            icons: delegateRoot.showStackTile ? delegateRoot.stackPreviewIcons : delegateRoot.appStackPreviewIcons
            active: mouseArea.containsMouse
            dropActive: delegateRoot.stackDropActive
            // Corners are stored per mille in a stack's own settings.
            cornerSize: delegateRoot.stackOption("cornerSize", -1) >= 0
                ? delegateRoot.stackOption("cornerSize", -1) / 1000 : Plasmoid.configuration.stackCornerSize
            cornerCurve: delegateRoot.stackOption("cornerCurve", -1) >= 0
                ? delegateRoot.stackOption("cornerCurve", -1) / 1000 : Plasmoid.configuration.stackCornerCurve
            animationMs: delegateRoot.stackOption("tileAnimationMs", Plasmoid.configuration.stackTileAnimationMs)
        }
    }

    // Drag-off-to-unpin visual badge cue
    Rectangle {
        visible: mouseArea.draggedOutsideToUnpin
        anchors.centerIn: parent
        width: unpinLabel.implicitWidth + 14
        height: 22
        radius: 11
        color: Kirigami.Theme.negativeTextColor
        z: 20

        Text {
            id: unpinLabel
            anchors.centerIn: parent
            text: i18n("Unpin")
            color: "#ffffff"
            font.pixelSize: 11
            font.bold: true
        }
    }

    readonly property bool isGroupedTask: isGroupParent && childCount > 1
    readonly property bool containsPointer: mouseArea.containsMouse

    readonly property bool tooltipBlockedByDiagonalMove: Boolean(delegateRoot.rootRef
        && delegateRoot.rootRef.tooltipSwitchLocked
        && delegateRoot.rootRef.activeInteractiveTooltipOwner
        && delegateRoot.rootRef.activeInteractiveTooltipOwner !== delegateRoot)

    onTooltipBlockedByDiagonalMoveChanged: {
        if (!tooltipBlockedByDiagonalMove && mouseArea.containsMouse) {
            const anyPopupOpen = Boolean((delegateRoot.groupDialogRef && delegateRoot.groupDialogRef.visible)
                || (delegateRoot.tooltipDialogRef && delegateRoot.tooltipDialogRef.visible));
            if (delegateRoot.isGroupedTask && delegateRoot.groupDialogRef) {
                if (delegateRoot.showTooltips && !mouseArea.isDragging) {
                    if (delegateRoot.tooltipDialogRef && delegateRoot.tooltipDialogRef.visible) {
                        delegateRoot.tooltipDialogRef.closePopup();
                    }
                    delegateRoot.groupDialogRef.scheduleHoverOpen(delegateRoot, anyPopupOpen);
                }
            } else {
                if (delegateRoot.groupDialogRef
                        && delegateRoot.groupDialogRef.visible
                        && delegateRoot.groupDialogRef.ownerDelegate !== delegateRoot) {
                    delegateRoot.groupDialogRef.closePopup();
                }
                if (delegateRoot.hoverOpensTooltip && !mouseArea.isDragging && delegateRoot.tooltipDialogRef) {
                    delegateRoot.tooltipDialogRef.scheduleHoverOpen(delegateRoot, anyPopupOpen);
                }
            }
        }
    }

    Component.onDestruction: {
        // A drag can also end by this tile being destroyed: end its drag-to-create state too.
        if (mouseArea.appDropTarget) {
            mouseArea.clearAppDrop();
        }
        mouseArea.clearPinDrag();
        if (delegateRoot.groupDialogRef) {
            delegateRoot.groupDialogRef.notifyOwnerDestroyed(delegateRoot);
        }
        if (delegateRoot.tooltipDialogRef) {
            delegateRoot.tooltipDialogRef.notifyOwnerDestroyed(delegateRoot);
        }
        if (delegateRoot.rootRef && delegateRoot.rootRef.activeInteractiveTooltipOwner === delegateRoot) {
            delegateRoot.rootRef.activeInteractiveTooltipOwner = null;
            delegateRoot.rootRef.clearTooltipSwitchLock();
        }
    }

    // Hover & click interaction area; single-app tooltips use TaskToolTipDialog (with Fluctus
    // Liquid Glass support), while grouped tasks (childCount > 1) use GroupDialog directly.
    Item {
        anchors.fill: parent

        MouseArea {
            id: mouseArea
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton

            property point pressPos: Qt.point(0, 0)
            property bool isDragging: false
            property bool movedDuringDrag: false
            property bool draggedOutsideToUnpin: false
            property bool suppressNextClick: false
            // The stack tile this drag would drop into (lit up), or null. A stack only becomes
            // the target after the pointer rests on the middle of it for `stackDwellMs`;
            // elsewhere it moves aside like any tile, so pins can be dragged past it.
            property var stackDropCandidate: null
            property var stackDwellTarget: null
            readonly property int stackDwellMs: 350
            readonly property Timer stackDwellTimer: Timer {
                interval: mouseArea.stackDwellMs
                onTriggered: {
                    const target = mouseArea.stackDwellTarget;
                    if (target && mouseArea.isDragging) {
                        mouseArea.stackDropCandidate = target;
                        target.stackDropActive = true; // always breathe; a duplicate is refused on release
                    }
                }
            }
            // Row this tile had when the drag started (a plain int, never a QModelIndex). Dropping
            // onto a stack moves the tile back here, so the pins end where they began even though
            // the live "move aside" reordered them while the pointer crossed other tiles.
            property int dragOriginIndex: -1

            // Drag-to-create (#42): the pinned app tile under the pointer, the policy's last answer
            // for it (0 reorder, 1 wait, 2 arming, 3 ready) and what it was asked with. Only set
            // while the stackDragToCreate setting is on.
            property var appDropTarget: null
            property int appDropIntent: 0
            property real appDropOffset: 0
            property bool appDropFromLower: false
            // The policy only moves on when it is asked, so keep asking while the pointer rests.
            readonly property Timer appDropTick: Timer {
                interval: 50
                repeat: true
                running: mouseArea.isDragging && mouseArea.appDropTarget !== null
                    && DragToCreate.needsTick(mouseArea.appDropIntent)
                onTriggered: mouseArea.askAppDropIntent()
            }

            function askAppDropIntent() {
                const target = mouseArea.appDropTarget;
                if (!target) {
                    return;
                }
                mouseArea.appDropIntent = Plasmoid.dragIntentUpdate(true, 2, target.launcherUrl.toString(),
                                                                    mouseArea.appDropOffset,
                                                                    mouseArea.appDropFromLower);
                const ready = mouseArea.appDropIntent === DragToCreate.Intent.Ready;
                if (ready && !target.appStackDropActive) {
                    target.appStackPreviewIcons = [target.tileIcon, delegateRoot.tileIcon];
                }
                target.appStackDropActive = ready;
            }

            // Ends the drag-to-create hover: the target's preview fades out and the policy forgets
            // the drag. With `keepPreview` the preview stays, to become the stack itself.
            function clearAppDrop(keepPreview = false) {
                if (mouseArea.appDropTarget && !keepPreview) {
                    mouseArea.appDropTarget.appStackDropActive = false;
                }
                mouseArea.appDropTarget = null;
                mouseArea.appDropIntent = 0;
                Plasmoid.resetDragIntent();
            }

            // Ends the drag-to-create dimming, if this tile started it.
            function clearPinDrag() {
                const dock = delegateRoot.rootRef;
                if (dock && dock.pinDragSource === delegateRoot) {
                    dock.pinDragSource = null;
                    dock.pinDragSourceValid = false;
                    dock.validPinUrls = [];
                }
            }

            // Ends the stack-drop hover. With `commit`, adds this tile's app to that stack.
            // Nothing is unpinned or removed: the pin stays exactly where it is.
            function finishStackDrop(commit) {
                const target = stackDropCandidate;
                stackDropCandidate = null;
                stackDwellTarget = null;
                stackDwellTimer.stop();
                if (!target) {
                    return;
                }
                target.stackDropActive = false;
                if (!commit) {
                    return;
                }
                const result = Plasmoid.addAppsToStack(target.stackId, [delegateRoot.launcherUrl],
                                                       Qt.CopyAction, [], []);
                if (result.added.length > 0) {
                    target.playStackBounce();
                } else {
                    target.playStackShake();
                }
            }

            function freshModelIndex() {
                if (!delegateRoot.tasksModelRef || delegateRoot.taskIndex < 0
                        || delegateRoot.taskIndex >= delegateRoot.tasksModelRef.count) {
                    return null;
                }
                return delegateRoot.tasksModelRef.makeModelIndex(delegateRoot.taskIndex);
            }

            function checkDraggedFarOutside(ptInDock) {
                if (!delegateRoot.dragOffToUnpin || !delegateRoot.isPinned || !delegateRoot.dockLayoutRef) {
                    return false;
                }
                const pill = delegateRoot.dockLayoutRef.pillRect;
                const threshold = Math.max(76, (delegateRoot.isHorizontalDock ? pill.height : pill.width) * 1.35);
                switch (delegateRoot.dockEdge) {
                case 0: // Bottom
                    return ptInDock.y < (pill.y - threshold);
                case 1: // Top
                    return ptInDock.y > (pill.y + pill.height + threshold);
                case 2: // Left
                    return ptInDock.x > (pill.x + pill.width + threshold);
                case 3: // Right
                    return ptInDock.x < (pill.x - threshold);
                default:
                    return false;
                }
            }

            onContainsMouseChanged: {
                if (containsMouse) {
                    const anyPopupOpen = Boolean((delegateRoot.groupDialogRef && delegateRoot.groupDialogRef.visible)
                        || (delegateRoot.tooltipDialogRef && delegateRoot.tooltipDialogRef.visible));
                    if (delegateRoot.isGroupedTask && delegateRoot.groupDialogRef) {
                        const alreadyOwner = delegateRoot.groupDialogRef.visible
                            && delegateRoot.groupDialogRef.ownerDelegate === delegateRoot;
                        if (alreadyOwner || (delegateRoot.showTooltips && !isDragging && !delegateRoot.tooltipBlockedByDiagonalMove)) {
                            if (delegateRoot.tooltipDialogRef && delegateRoot.tooltipDialogRef.visible) {
                                delegateRoot.tooltipDialogRef.closePopup();
                            }
                            delegateRoot.groupDialogRef.scheduleHoverOpen(delegateRoot, anyPopupOpen);
                        }
                    } else if (!delegateRoot.tooltipBlockedByDiagonalMove) {
                        if (delegateRoot.groupDialogRef
                                && delegateRoot.groupDialogRef.visible
                                && delegateRoot.groupDialogRef.ownerDelegate !== delegateRoot) {
                            delegateRoot.groupDialogRef.closePopup();
                        }
                        if (delegateRoot.hoverOpensTooltip && !isDragging && delegateRoot.tooltipDialogRef) {
                            delegateRoot.tooltipDialogRef.scheduleHoverOpen(delegateRoot, anyPopupOpen);
                        }
                    }
                } else {
                    if (delegateRoot.tooltipDialogRef) {
                        delegateRoot.tooltipDialogRef.notifyOwnerExited(delegateRoot);
                    }
                    if (delegateRoot.groupDialogRef) {
                        delegateRoot.groupDialogRef.notifyOwnerExited(delegateRoot);
                    }
                }
            }

            onPressed: function(mouse) {
                if (mouse.button === Qt.LeftButton) {
                    pressPos = Qt.point(mouse.x, mouse.y);
                    isDragging = false;
                    movedDuringDrag = false;
                    draggedOutsideToUnpin = false;
                    suppressNextClick = false;
                } else if (mouse.button === Qt.RightButton) {
                    mouse.accepted = true;
                    if (delegateRoot.groupDialogRef) {
                        delegateRoot.groupDialogRef.closePopup();
                    }
                    if (delegateRoot.tooltipDialogRef) {
                        delegateRoot.tooltipDialogRef.closePopup();
                    }
                    if (delegateRoot.contextMenuRef) {
                        delegateRoot.contextMenuRef.openForDelegate(delegateRoot);
                    }
                }
            }

            onPositionChanged: function(mouse) {
                if (!(mouse.buttons & Qt.LeftButton) || !delegateRoot.dockLayoutRef || !delegateRoot.tasksModelRef) {
                    return;
                }
                const dx = mouse.x - pressPos.x;
                const dy = mouse.y - pressPos.y;
                if (!isDragging && Math.hypot(dx, dy) >= Qt.styleHints.startDragDistance) {
                    isDragging = true;
                    dragOriginIndex = delegateRoot.taskIndex;
                    mouseArea.clearAppDrop();
                    if (delegateRoot.rootRef && Plasmoid.configuration.stackDragToCreate && delegateRoot.tasksModelRef) {
                        // Which apps can make a stack, matched the way the swap will match them.
                        const valid = Plasmoid.stackablePinUrls(delegateRoot.tasksModelRef.launcherList);
                        delegateRoot.rootRef.validPinUrls = valid;
                        delegateRoot.rootRef.pinDragSourceValid = !delegateRoot.isStack
                            && valid.indexOf(delegateRoot.launcherUrl.toString()) >= 0;
                        delegateRoot.rootRef.pinDragSource = delegateRoot;
                    }
                    if (delegateRoot.tooltipDialogRef) {
                        delegateRoot.tooltipDialogRef.closePopup();
                    }
                    if (delegateRoot.groupDialogRef && delegateRoot.groupDialogRef.ownerDelegate === delegateRoot) {
                        delegateRoot.groupDialogRef.closePopup();
                    }
                }
                if (isDragging) {
                    const pt = delegateRoot.mapToItem(delegateRoot.dockLayoutRef, mouse.x, mouse.y);
                    draggedOutsideToUnpin = checkDraggedFarOutside(pt);

                    if (draggedOutsideToUnpin) {
                        finishStackDrop(false);
                        mouseArea.clearAppDrop();
                        if (delegateRoot.rootRef) {
                            delegateRoot.rootRef.activeDropIndex = -1;
                        }
                        return;
                    }

                    delegateRoot.dockLayoutRef.updatePointer(pt.x, pt.y);

                    // Over a stack tile (resting coordinates) the tiles hold still; after a short
                    // rest on its middle it lights up and a release adds this app to the stack.
                    // A stack is never dropped into a stack (it reorders like any other tile).
                    // Anywhere on its slot the stack holds still (reordering there would slide it
                    // out from under the pointer); only its middle half arms the drop.
                    let onStack = false;
                    let overStack = null;
                    if (!delegateRoot.isStack && delegateRoot.launcherUrl.toString().length > 0) {
                        const slot = delegateRoot.dockLayoutRef.restingSlotAt(pt.x, pt.y);
                        const slotItem = slot >= 0 ? delegateRoot.dockLayoutRef.itemAtIndex(slot) : null;
                        onStack = Boolean(slotItem && slotItem !== delegateRoot && slotItem.stackKnown);
                        if (onStack && delegateRoot.dockLayoutRef.restingSlotAt(pt.x, pt.y, 0.5) === slot) {
                            overStack = slotItem;
                        }
                    }
                    if (overStack !== stackDwellTarget) {
                        if (stackDropCandidate) {
                            stackDropCandidate.stackDropActive = false;
                            stackDropCandidate = null;
                        }
                        stackDwellTarget = overStack;
                        if (overStack) {
                            stackDwellTimer.restart();
                        } else {
                            stackDwellTimer.stop();
                        }
                    }
                    // Drag-to-create (#42): resting on the middle of another pinned app can turn both
                    // into a new stack. Wait, arming and ready hold the tiles still like a stack does;
                    // reorder falls through to the live move. Setting off: appTarget stays null.
                    let appTarget = null;
                    let appSlot = -1;
                    let appOffset = NaN;
                    if (Plasmoid.configuration.stackDragToCreate) {
                        const slot = delegateRoot.dockLayoutRef.restingSlotAt(pt.x, pt.y);
                        const slotItem = slot >= 0 ? delegateRoot.dockLayoutRef.itemAtIndex(slot) : null;
                        const offset = delegateRoot.dockLayoutRef.restingSlotOffset(pt.x, pt.y);
                        if (DragToCreate.isAppTarget({
                                enabled: Plasmoid.configuration.stackDragToCreate === true,
                                onStack: onStack,
                                draggedIsStack: delegateRoot.isStack,
                                // "Pinned" here means pinned exactly once, as the swap needs.
                                draggedIsPinned: Boolean(delegateRoot.rootRef && delegateRoot.rootRef.pinDragSourceValid),
                                hasSlotItem: Boolean(slotItem),
                                slotIsSelf: slotItem === delegateRoot,
                                slotIsPinned: Boolean(slotItem && delegateRoot.rootRef
                                    && delegateRoot.rootRef.validPinUrls.indexOf(slotItem.launcherUrl.toString()) >= 0),
                                slotIsStack: Boolean(slotItem && slotItem.isStack),
                                offset: offset
                            })) {
                            appTarget = slotItem;
                            appSlot = slot;
                            appOffset = offset;
                        }
                    }
                    if (appTarget !== mouseArea.appDropTarget) {
                        mouseArea.clearAppDrop();
                        mouseArea.appDropTarget = appTarget;
                    }
                    if (appTarget) {
                        mouseArea.appDropOffset = appOffset;
                        mouseArea.appDropFromLower = DragToCreate.approachesFromLower(delegateRoot.taskIndex, appSlot);
                        mouseArea.askAppDropIntent();
                        if (DragToCreate.holdsTiles(mouseArea.appDropIntent)) {
                            if (delegateRoot.rootRef) {
                                delegateRoot.rootRef.activeDropIndex = -1;
                            }
                            return;
                        }
                    }
                    if (onStack) {
                        if (delegateRoot.rootRef) {
                            delegateRoot.rootRef.activeDropIndex = -1;
                        }
                        return;
                    }

                    const targetIdx = delegateRoot.dockLayoutRef.restingDragTargetIndex(
                        pt.x,
                        pt.y,
                        delegateRoot.taskIndex
                    );
                    if (delegateRoot.rootRef) {
                        delegateRoot.rootRef.activeDropIndex = targetIdx;
                    }
                    if (delegateRoot.taskIndex >= 0 && targetIdx !== delegateRoot.taskIndex) {
                        delegateRoot.tasksModelRef.move(delegateRoot.taskIndex, targetIdx);
                        movedDuringDrag = true;
                    }
                }
            }

            onReleased: function(mouse) {
                if (mouse.button === Qt.LeftButton && isDragging) {
                    suppressNextClick = true;
                    if (delegateRoot.rootRef) {
                        delegateRoot.rootRef.activeDropIndex = -1;
                    }
                    const appTarget = mouseArea.appDropTarget;
                    const action = DragToCreate.releaseAction({
                        hasAppTarget: appTarget !== null,
                        appIntent: mouseArea.appDropIntent,
                        draggedOutside: draggedOutsideToUnpin,
                        hasStackCandidate: stackDropCandidate !== null,
                        draggedIsPinned: delegateRoot.isPinned,
                        movedDuringDrag: movedDuringDrag
                    });
                    const targetUrl = appTarget ? appTarget.launcherUrl.toString() : "";
                    const draggedUrl = delegateRoot.launcherUrl.toString();
                    const makesStack = action === "create" && Boolean(delegateRoot.tasksModelRef && delegateRoot.rootRef);
                    mouseArea.clearAppDrop(makesStack);
                    mouseArea.clearPinDrag();
                    finishStackDrop(action === "stack");
                    const model = delegateRoot.tasksModelRef;
                    if (model && (action === "create" || action === "stack")) {
                        // Added to a stack, refused, or turned into a new stack: the pins keep their
                        // saved order, so undo the live reordering and save nothing here.
                        const back = DragToCreate.undoMoveTarget(delegateRoot.taskIndex, dragOriginIndex,
                                                                 model.count, movedDuringDrag);
                        if (back >= 0) {
                            model.move(delegateRoot.taskIndex, back);
                        }
                        movedDuringDrag = false;
                        // The new stack replaces both pins, which destroys this delegate: build it
                        // after this handler returns, from plain strings only.
                        if (makesStack) {
                            delegateRoot.rootRef.stackPreviewTile = appTarget;
                            Qt.callLater(delegateRoot.rootRef.createStackFromDrag, targetUrl, draggedUrl);
                        }
                    } else if (model && action === "settle") {
                        // Released on an app before its stack was ready: the tiles held still, so the
                        // reorder this drag was making never ran. Do it now, as the drag would have.
                        const layout = delegateRoot.dockLayoutRef;
                        if (layout && delegateRoot.taskIndex >= 0) {
                            const pt = delegateRoot.mapToItem(layout, mouse.x, mouse.y);
                            const targetIdx = layout.restingDragTargetIndex(pt.x, pt.y, delegateRoot.taskIndex);
                            if (targetIdx !== delegateRoot.taskIndex) {
                                model.move(delegateRoot.taskIndex, targetIdx);
                            }
                        }
                        model.syncLaunchers();
                    } else if (model && action === "unpin") {
                        model.requestRemoveLauncher(delegateRoot.launcherUrl);
                    } else if (model && action === "sync") {
                        model.syncLaunchers();
                    }
                    isDragging = false;
                    movedDuringDrag = false;
                    draggedOutsideToUnpin = false;
                }
            }

            onCanceled: {
                finishStackDrop(false);
                mouseArea.clearAppDrop();
                mouseArea.clearPinDrag();
                if (delegateRoot.rootRef) {
                    delegateRoot.rootRef.activeDropIndex = -1;
                }
                if (isDragging && movedDuringDrag && delegateRoot.tasksModelRef) {
                    delegateRoot.tasksModelRef.syncLaunchers();
                }
                isDragging = false;
                movedDuringDrag = false;
                draggedOutsideToUnpin = false;
                suppressNextClick = false;
            }

            onClicked: function(mouse) {
                if (suppressNextClick || isDragging || movedDuringDrag) {
                    suppressNextClick = false;
                    return;
                }
                const idx = freshModelIndex();
                if (!idx) {
                    return;
                }
                if (mouse.button === Qt.RightButton) {
                    return;
                }
                if (delegateRoot.isStack) {
                    // Never activate or launch the anchor: a click opens (or closes) the stack.
                    if (delegateRoot.tooltipDialogRef) {
                        delegateRoot.tooltipDialogRef.toggleStack(delegateRoot);
                    }
                    return;
                }
                if (mouse.button === Qt.MiddleButton) {
                    if (delegateRoot.tooltipDialogRef) {
                        delegateRoot.tooltipDialogRef.closePopup();
                    }
                    delegateRoot.tasksModelRef.requestNewInstance(idx);
                    return;
                }
                if (delegateRoot.isGroupedTask && delegateRoot.groupDialogRef) {
                    if (delegateRoot.tooltipDialogRef) {
                        delegateRoot.tooltipDialogRef.closePopup();
                    }
                    delegateRoot.groupDialogRef.handleIconClick(delegateRoot);
                    return;
                }
                if (delegateRoot.isLauncher) {
                    delegateRoot.tasksModelRef.requestActivate(idx);
                } else if (delegateRoot.isActive && delegateRoot.minimizeActiveOnClick) {
                    delegateRoot.tasksModelRef.requestToggleMinimized(idx);
                } else {
                    delegateRoot.tasksModelRef.requestActivate(idx);
                }
            }

            onWheel: function(wheel) {
                if (delegateRoot.isLauncher) {
                    return;
                }
                const idx = freshModelIndex();
                if (!idx) {
                    return;
                }
                if (wheel.angleDelta.y > 0) {
                    delegateRoot.tasksModelRef.requestActivate(idx);
                } else if (wheel.angleDelta.y < 0 && delegateRoot.isActive && delegateRoot.isMinimizable) {
                    delegateRoot.tasksModelRef.requestToggleMinimized(idx);
                }
            }
        }
    }

    // ── Pixel-exact overlay layer ────────────────────────────────────────────────
    // The delegate is authored at its *magnified* logical size and GPU-scaled down by
    // restingScale at rest, so anything drawn directly in it lands on fractional pixels and
    // is resampled (blurry dots, smeared symbolic glyphs, 4 px text). This layer counter-scales
    // by exactly 1 / restingScale, so at rest its children map 1:1 onto physical pixels. It is
    // anchored to the corner DockPhysicsEngine snaps to the device-pixel grid when settled, and
    // every coordinate below is an integer number of physical pixels.
    // While magnifying, the combined transform is the smooth magnification factor (constant
    // overlay scale → zero per-frame bindings here); vector content (rects, CurveRenderer glyph
    // and text) stays sharp at any zoom.
    Item {
        id: overlay
        z: 15

        readonly property real dpr: delegateRoot.dockLayoutRef
            ? Math.max(0.5, delegateRoot.dockLayoutRef.devicePixelRatio) : 1.0
        readonly property int sidePx: Math.max(1, Math.round(delegateRoot.effectiveBaseSize * dpr))
        readonly property real side: sidePx / dpr
        readonly property real r: delegateRoot.restingScale

        // Integer physical-pixel count for a logical length, with a logical minimum.
        function npx(v, minLogical) {
            return Math.max(Math.max(1, Math.round(minLogical * dpr)), Math.round(v * dpr));
        }
        // Same, but with parity matched to `extentPx` so the span centres exactly on whole pixels.
        function centredPx(v, minLogical, extentPx) {
            const n = npx(v, minLogical);
            return (((n - extentPx) % 2) + 2) % 2 === 0 ? n : n + 1;
        }
        function px(n) { return n / dpr; }

        width: side
        height: side
        transformOrigin: Item.TopLeft
        scale: 1.0 / r
        // Pin to the engine's pixel-aligned corner: leading edge + screen-edge base.
        x: delegateRoot.dockEdge === 3 ? delegateRoot.width - side / r : 0
        y: delegateRoot.dockEdge === 0 ? delegateRoot.height - side / r : 0

        // Glyph/text rendering: hinted native glyphs 1:1 at rest, resolution-independent curves when zoomed.
        readonly property int textRenderType: delegateRoot.isMagnifying ? Text.CurveRendering : Text.NativeRendering

        // SmartLauncher progress bar (bottom of icon)
        Rectangle {
            id: progressTrack
            visible: delegateRoot.smartProgressVisible
            readonly property int insetPx: overlay.npx(6 * overlay.r, 2)
            readonly property int hPx: overlay.npx(4 * overlay.r, 2)
            readonly property int bottomPx: overlay.npx(8 * overlay.r, 2)
            x: overlay.px(insetPx)
            y: overlay.px(overlay.sidePx - bottomPx - hPx)
            width: overlay.px(Math.max(2, overlay.sidePx - 2 * insetPx))
            height: overlay.px(hPx)
            radius: height * 0.5
            color: Qt.rgba(0, 0, 0, 0.55)

            Rectangle {
                width: overlay.px(Math.round(Math.max(0, Math.min(1, delegateRoot.smartProgress)) * progressTrack.width * overlay.dpr))
                height: parent.height
                radius: parent.radius
                color: Kirigami.Theme.highlightColor
            }
        }

        // Customizable Running / Active / Attention Indicator
        // indicatorStyle: 0 = Pill Bar, 1 = Classic Dot, 2 = Glowing Underline, 3 = Minimal Line, 4 = None
        // indicatorPosition: 0 = Screen Edge (Outer), 1 = Inside Icon
        Item {
            id: indicatorHolder
            visible: delegateRoot.indicatorStyle !== 4
                && (delegateRoot.isWindow || delegateRoot.isGroupParent || delegateRoot.isDemandingAttention
                    || delegateRoot.stackHasRunningApp)

            readonly property real b: overlay.side
            readonly property real r: overlay.r
            // Lengths in resting logical px (legacy delegate-unit formulas × restingScale).
            readonly property real primaryLen: {
                switch (delegateRoot.indicatorStyle) {
                case 1: return Math.max(6 * r, b * 0.10);
                case 2: return delegateRoot.isActive ? Math.max(18 * r, b * 0.42) : Math.max(10 * r, b * 0.22);
                case 3: return delegateRoot.isActive ? Math.max(14 * r, b * 0.30) : Math.max(8 * r, b * 0.16);
                case 0:
                default: return delegateRoot.isActive ? Math.max(12 * r, b * 0.24) : Math.max(6 * r, b * 0.11);
                }
            }
            readonly property real crossLen: {
                switch (delegateRoot.indicatorStyle) {
                case 1: return primaryLen;
                case 2: return Math.max(4 * r, b * 0.065);
                case 3: return 2.5 * r;
                case 0:
                default: return Math.max(5 * r, b * 0.08);
                }
            }
            readonly property int primaryPx: overlay.centredPx(primaryLen, 3, overlay.sidePx)
            readonly property int crossPx: delegateRoot.indicatorStyle === 1
                ? primaryPx
                : overlay.npx(crossLen, delegateRoot.indicatorStyle === 3 ? 1 : 2)
            // Outer position: centre the indicator in the gap between the icon and the dock's
            // outer edge (pill padding or screen-edge padding) instead of overlapping the icon.
            readonly property int marginPx: Math.round(delegateRoot.iconMargin * overlay.dpr)
            readonly property int gapPx: Math.round(delegateRoot.indicatorOutset * overlay.dpr) + marginPx
            readonly property int outsetPx: gapPx >= crossPx + marginPx + 2
                ? Math.round(gapPx / 2 - marginPx + crossPx / 2)
                : 0
            readonly property int insetPx: delegateRoot.indicatorPosition === 1 ? overlay.npx(4 * r, 1) : -outsetPx
            readonly property int glowPadPx: overlay.npx(3 * r, 1)
            readonly property color indicatorColor: {
                if (delegateRoot.isDemandingAttention) {
                    return Kirigami.Theme.negativeTextColor;
                }
                switch (delegateRoot.indicatorColorMode) {
                case 1: return Kirigami.Theme.textColor;
                case 2: return Kirigami.Theme.highlightColor;
                default: return delegateRoot.isActive ? Kirigami.Theme.highlightColor : Kirigami.Theme.textColor;
                }
            }

            readonly property int wPx: delegateRoot.isHorizontalDock ? primaryPx : crossPx
            readonly property int hPx: delegateRoot.isHorizontalDock ? crossPx : primaryPx

            width: overlay.px(wPx)
            height: overlay.px(hPx)
            x: overlay.px(delegateRoot.isHorizontalDock
                ? (overlay.sidePx - wPx) / 2
                : (delegateRoot.dockEdge === 2 ? insetPx : overlay.sidePx - wPx - insetPx))
            y: overlay.px(!delegateRoot.isHorizontalDock
                ? (overlay.sidePx - hPx) / 2
                : (delegateRoot.dockEdge === 1 ? insetPx : overlay.sidePx - hPx - insetPx))

            // Soft accent glow for Glowing Underline style
            Rectangle {
                visible: delegateRoot.indicatorStyle === 2
                readonly property int padPx: indicatorHolder.glowPadPx
                x: -overlay.px(padPx)
                y: -overlay.px(Math.max(1, padPx - 1))
                width: parent.width + 2 * overlay.px(padPx)
                height: parent.height + 2 * overlay.px(Math.max(1, padPx - 1))
                radius: Math.min(width, height) * 0.5
                color: indicatorHolder.indicatorColor
                opacity: delegateRoot.isActive ? 0.35 : 0.18
            }

            Rectangle {
                anchors.fill: parent
                radius: Math.min(width, height) * 0.5
                color: indicatorHolder.indicatorColor
                opacity: delegateRoot.isMinimized ? 0.45 : 0.95
            }
        }

        // SmartLauncher unread count badge OR group count badge (top-right)
        Rectangle {
            id: countBadge
            readonly property int sizePx: overlay.npx(Math.min(20, Math.max(11, overlay.side * 0.38)), 11)
            readonly property int wPx: Math.max(sizePx, Math.ceil(countLabel.implicitWidth * overlay.dpr) + Math.round(sizePx * 0.5))
            visible: delegateRoot.smartCountVisible || (delegateRoot.isGroupParent && delegateRoot.childCount > 1)
            x: overlay.px(overlay.sidePx - wPx)
            y: 0
            width: overlay.px(wPx)
            height: overlay.px(sizePx)
            radius: height * 0.5
            color: delegateRoot.smartCountVisible ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.highlightColor

            Text {
                id: countLabel
                x: overlay.px(Math.round((countBadge.wPx - implicitWidth * overlay.dpr) / 2))
                y: overlay.px(Math.round((countBadge.sizePx - implicitHeight * overlay.dpr) / 2))
                text: delegateRoot.smartCountVisible
                    ? (delegateRoot.smartCount > 99 ? "99+" : String(delegateRoot.smartCount))
                    : String(delegateRoot.childCount)
                color: "#ffffff"
                font.pixelSize: Math.max(8, Math.round(countBadge.height * 0.68))
                font.bold: true
                renderType: overlay.textRenderType
            }
        }

        // Shortcut index badge (shown smoothly while holding Meta when enabled in settings)
        Rectangle {
            id: indexBadge
            readonly property int sizePx: overlay.npx(Math.min(22, Math.max(12, overlay.side * 0.42)), 12)
            readonly property bool badgeActive: delegateRoot.showIndexBadge && delegateRoot.taskIndex >= 0 && delegateRoot.taskIndex < 9
            visible: opacity > 0.01 && delegateRoot.taskIndex >= 0 && delegateRoot.taskIndex < 9
            opacity: badgeActive ? 1.0 : 0.0
            scale: badgeActive ? 1.0 : 0.82
            x: 0
            y: 0
            width: overlay.px(sizePx)
            height: overlay.px(sizePx)
            radius: overlay.px(Math.max(2, Math.round(sizePx * 0.28)))
            color: Qt.rgba(0, 0, 0, 0.72)
            border.width: overlay.px(1)
            border.color: Qt.rgba(1, 1, 1, 0.22)

            Behavior on opacity { enabled: delegateRoot.durationFactor > 0; NumberAnimation { duration: Math.round(90 * delegateRoot.durationFactor); easing.type: Easing.OutCubic } }
            Behavior on scale { enabled: delegateRoot.durationFactor > 0; NumberAnimation { duration: Math.round(90 * delegateRoot.durationFactor); easing.type: Easing.OutCubic } }

            Text {
                x: overlay.px(Math.round((indexBadge.sizePx - implicitWidth * overlay.dpr) / 2))
                y: overlay.px(Math.round((indexBadge.sizePx - implicitHeight * overlay.dpr) / 2))
                text: String(delegateRoot.taskIndex + 1)
                color: "#ffffff"
                font.pixelSize: Math.max(8, Math.round(indexBadge.height * 0.62))
                font.bold: true
                renderType: overlay.textRenderType
            }
        }

        // Clickable Audio / Mute Indicator Badge (top-right unless the count badge occupies it).
        // The speaker glyph is drawn as vector paths with the CurveRenderer (analytic coverage AA in
        // the fragment shader), so it is sharp at 1:1 and stays sharp under magnification, unlike a
        // pre-rasterized 16 px symbolic icon resampled to ~8 px.
        Rectangle {
            id: audioBadge
            readonly property int sizePx: overlay.npx(Math.min(20, Math.max(11, overlay.side * 0.40)), 11)
            readonly property bool countBadgeVisible: countBadge.visible
            visible: delegateRoot.hasAudioStream && !(delegateRoot.showIndexBadge && countBadgeVisible)
            x: countBadgeVisible ? 0 : overlay.px(overlay.sidePx - sizePx)
            y: 0
            width: overlay.px(sizePx)
            height: overlay.px(sizePx)
            radius: height * 0.5
            color: delegateRoot.isAudioMuted
                ? Kirigami.Theme.negativeTextColor
                : (audioMouseArea.containsMouse
                    ? Qt.rgba(Kirigami.Theme.highlightColor.r, Kirigami.Theme.highlightColor.g, Kirigami.Theme.highlightColor.b, 0.90)
                    : Qt.rgba(0, 0, 0, 0.55))

            Behavior on color { enabled: delegateRoot.durationFactor > 0; ColorAnimation { duration: Math.round(100 * delegateRoot.durationFactor) } }

            // 16×16 design grid (Breeze-style speaker), uniformly scaled into the badge.
            Shape {
                id: speakerGlyph
                readonly property real glyphSize: audioBadge.width * 0.70
                width: 16
                height: 16
                x: (audioBadge.width - glyphSize) * 0.5
                y: (audioBadge.height - glyphSize) * 0.5
                transformOrigin: Item.TopLeft
                scale: glyphSize / 16
                preferredRendererType: Shape.CurveRenderer

                // Speaker body
                ShapePath {
                    strokeWidth: -1
                    fillColor: "#ffffff"
                    startX: 1.5; startY: 5.5
                    PathLine { x: 4.5; y: 5.5 }
                    PathLine { x: 8.5; y: 1.5 }
                    PathLine { x: 8.5; y: 14.5 }
                    PathLine { x: 4.5; y: 10.5 }
                    PathLine { x: 1.5; y: 10.5 }
                    PathLine { x: 1.5; y: 5.5 }
                }
                // Sound waves (playing)
                ShapePath {
                    strokeColor: delegateRoot.isAudioMuted ? "transparent" : "#ffffff"
                    strokeWidth: 1.6
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    startX: 10.8; startY: 5.6
                    PathArc { x: 10.8; y: 10.4; radiusX: 3.4; radiusY: 3.4 }
                }
                ShapePath {
                    strokeColor: delegateRoot.isAudioMuted ? "transparent" : "#ffffff"
                    strokeWidth: 1.6
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    startX: 12.6; startY: 3.2
                    PathArc { x: 12.6; y: 12.8; radiusX: 6.2; radiusY: 6.2 }
                }
                // Mute cross
                ShapePath {
                    strokeColor: delegateRoot.isAudioMuted ? "#ffffff" : "transparent"
                    strokeWidth: 1.6
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    startX: 10.5; startY: 5.5
                    PathLine { x: 15; y: 10.5 }
                    PathMove { x: 15; y: 5.5 }
                    PathLine { x: 10.5; y: 10.5 }
                }
            }

            MouseArea {
                id: audioMouseArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: function(mouse) {
                    mouse.accepted = true;
                    if (delegateRoot.audioTrackerRef) {
                        delegateRoot.audioTrackerRef.toggleMuteForTask(
                            delegateRoot.appPid,
                            delegateRoot.appName,
                            delegateRoot.appId
                        );
                    }
                }
            }
        }
    }
}
