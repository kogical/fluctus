// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import org.kde.plasma.extras as PlasmaExtras
import org.kde.plasma.plasmoid
import org.kde.plasma.private.mpris as Mpris
import org.kde.taskmanager as TaskManager

// Native KDE Plasma context menu (wraps QMenu via PlasmaExtras.Menu)
// Dynamically assembles enabled sections in the user's configured order so every
// section can be toggled or reordered in Settings without dangling separators.
PlasmaExtras.Menu {
    id: menu

    property var tasksModelRef
    property var virtualDesktopInfoRef
    property var activityInfoRef
    property var audioTrackerRef
    property var mprisModelRef
    property var sectionOrder: defaultSectionOrder
    property var disabledSections: []
    property bool showSectionHeaders: true

    property var modelIndex
    property int appPid: 0
    property string appName: ""
    property string appId: ""
    property bool hasAudioStream: false
    property bool isAudioMuted: false
    property bool isLauncher: false
    property bool isStack: false
    property string stackId: ""
    property bool stackKnown: false
    /// Called with (action, stackId) for "open", "rename" and "icon"; set by main.qml.
    property var stackActionHandler: null
    // Set by openForDelegate's options for one opening (an app in a stack's grid): an extra
    // `{header, items: [{text, icon, callback}]}` section, and how to launch an app that has
    // no row in TasksModel.
    property var extraSection: null
    property var launchFallback: null
    property bool isWindow: false
    property bool isGroupParent: false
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
    property url launcherUrl
    property url launcherUrlFull

    property var mprisPlayer: null
    property bool canLaunchOnDiscreteGpu: false
    property bool canConfigureApplet: false
    property bool canConfigurePanel: false

    // Separate QObject parent for dynamically created MenuItems so QMenuProxy::event(ChildAdded)
    // never appends them to the underlying QMenu before properties (separator, text, order) are set.
    readonly property QtObject itemOwner: QtObject {}

    readonly property var defaultSectionOrder: [
        "media",
        "recentFiles",
        "jumpLists",
        "taskActions",
        "window",
        "config",
        "close"
    ]
    readonly property bool isOpen: status === PlasmaExtras.Menu.Opening || status === PlasmaExtras.Menu.Open
    readonly property bool hasLauncherUrl: launcherUrl.toString().length > 0
    readonly property bool isPinned: hasLauncherUrl && tasksModelRef
        ? tasksModelRef.launcherPosition(launcherUrl) >= 0
        : false
    readonly property bool hasMultipleActivities: Boolean(activityInfoRef && activityInfoRef.numberOfRunningActivities > 1)
    readonly property string nullActivityUuid: "00000000-0000-0000-0000-000000000000"

    onStatusChanged: {
        if (status === PlasmaExtras.Menu.Closed) {
            mprisPlayer = null;
        }
    }

    Component.onDestruction: clearAllDynamicItems()

    function clearAllDynamicItems() {
        // QMenuProxy::clearMenuItems() clears QMenu (including addSection() items) and
        // deletes all MenuItems that were added via addMenuItem().
        clearMenuItems();
    }

    function createAction(text, iconName, callback, opts) {
        const extra = opts || {};
        return actionItemComponent.createObject(itemOwner, {
            text: text,
            icon: iconName || "",
            enabled: extra.enabled !== undefined ? Boolean(extra.enabled) : true,
            checkable: Boolean(extra.checkable),
            checked: Boolean(extra.checked),
            actionCallback: callback || null
        });
    }

    function createSeparator() {
        return separatorComponent.createObject(itemOwner);
    }

    function createSectionHeader(text) {
        return sectionHeaderComponent.createObject(itemOwner, {
            text: text
        });
    }

    function resolveMprisPlayer() {
        if (!mprisModelRef) {
            return null;
        }
        if (hasLauncherUrl || appPid > 0) {
            const direct = mprisModelRef.playerForLauncherUrl(launcherUrl, appPid);
            if (direct) {
                return direct;
            }
        }
        const fullUrlStr = launcherUrlFull ? launcherUrlFull.toString() : "";
        if (fullUrlStr.length > 0 && fullUrlStr !== launcherUrl.toString()) {
            const byFull = mprisModelRef.playerForLauncherUrl(launcherUrlFull, appPid);
            if (byFull) {
                return byFull;
            }
        }
        if (appId && appId.length > 0) {
            const idWithExt = appId.endsWith(".desktop") ? appId : (appId + ".desktop");
            const byAppId = mprisModelRef.playerForLauncherUrl("applications:" + idWithExt, appPid);
            if (byAppId) {
                return byAppId;
            }
        }
        return null;
    }

    function effectiveEnabledSections() {
        const known = defaultSectionOrder;
        const disabled = {};
        if (disabledSections && disabledSections.length > 0) {
            for (let i = 0; i < disabledSections.length; ++i) {
                disabled[String(disabledSections[i])] = true;
            }
        }

        const ordered = [];
        const seen = {};
        const configured = sectionOrder && sectionOrder.length > 0 ? sectionOrder : known;
        for (let i = 0; i < configured.length; ++i) {
            const id = String(configured[i]);
            if (known.indexOf(id) >= 0 && !seen[id]) {
                seen[id] = true;
                if (!disabled[id]) {
                    ordered.push(id);
                }
            }
        }
        for (let i = 0; i < known.length; ++i) {
            const id = known[i];
            if (!seen[id]) {
                seen[id] = true;
                if (!disabled[id]) {
                    ordered.push(id);
                }
            }
        }
        return ordered;
    }

    function buildMediaSection() {
        const items = [];
        const player = mprisPlayer;
        if (player && player.canControl) {
            const playing = player.playbackStatus === Mpris.PlaybackStatus.Playing;
            const stopped = player.playbackStatus === Mpris.PlaybackStatus.Stopped;

            items.push(createAction(i18n("Previous Track"), "media-skip-backward", function() {
                if (menu.mprisPlayer) {
                    menu.mprisPlayer.Previous();
                }
            }, { enabled: Boolean(player.canGoPrevious) }));

            items.push(createAction(
                playing ? i18n("Pause") : i18n("Play"),
                playing ? "media-playback-pause" : "media-playback-start",
                function() {
                    if (menu.mprisPlayer) {
                        if (playing) {
                            menu.mprisPlayer.Pause();
                        } else {
                            menu.mprisPlayer.Play();
                        }
                    }
                },
                { enabled: Boolean(playing ? player.canPause : player.canPlay) }
            ));

            items.push(createAction(i18n("Next Track"), "media-skip-forward", function() {
                if (menu.mprisPlayer) {
                    menu.mprisPlayer.Next();
                }
            }, { enabled: Boolean(player.canGoNext) }));

            items.push(createAction(i18n("Stop"), "media-playback-stop", function() {
                if (menu.mprisPlayer) {
                    menu.mprisPlayer.Stop();
                }
            }, { enabled: Boolean(player.canStop && !stopped) }));
        }

        if (hasAudioStream && Boolean(audioTrackerRef)) {
            items.push(createAction(i18n("Mute"), "audio-volume-muted", function() {
                if (menu.audioTrackerRef) {
                    menu.audioTrackerRef.toggleMuteForTask(menu.appPid, menu.appName, menu.appId);
                }
            }, { checkable: true, checked: menu.isAudioMuted }));
        }

        return { id: "media", header: i18n("Media"), items: items };
    }

    function buildRecentFilesSection() {
        const items = [];
        if (!hasLauncherUrl || !Plasmoid || typeof Plasmoid.recentDocumentActions !== "function") {
            return { id: "recentFiles", header: i18n("Recent Files"), items: items };
        }
        const docs = Plasmoid.recentDocumentActions(launcherUrl);
        if (!docs || docs.length === 0) {
            return { id: "recentFiles", header: i18n("Recent Files"), items: items };
        }

        const targetLauncher = menu.launcherUrl;
        for (let i = 0; i < docs.length; ++i) {
            const doc = docs[i];
            const docUrl = doc.url;
            items.push(createAction(doc.text, doc.iconName || "", function() {
                if (Plasmoid && typeof Plasmoid.openRecentDocument === "function") {
                    Plasmoid.openRecentDocument(targetLauncher, docUrl);
                }
            }));
        }
        items.push(createSeparator());
        items.push(createAction(i18n("Forget Recent Files"), "edit-clear-history", function() {
            if (Plasmoid && typeof Plasmoid.forgetRecentDocuments === "function") {
                Plasmoid.forgetRecentDocuments(targetLauncher);
            }
        }));
        return { id: "recentFiles", header: i18n("Recent Files"), items: items };
    }

    function buildJumpListsSection() {
        const items = [];
        if (!hasLauncherUrl || !Plasmoid || typeof Plasmoid.jumpListActions !== "function") {
            return { id: "jumpLists", header: i18n("App Actions"), items: items };
        }
        const actions = Plasmoid.jumpListActions(launcherUrl);
        if (!actions || actions.length === 0) {
            return { id: "jumpLists", header: i18n("App Actions"), items: items };
        }
        const targetLauncher = menu.launcherUrl;
        for (let i = 0; i < actions.length; ++i) {
            const act = actions[i];
            const actName = act.name;
            items.push(createAction(act.text, act.iconName || "", function() {
                Plasmoid.triggerJumpListAction(targetLauncher, actName);
            }));
        }
        return { id: "jumpLists", header: i18n("App Actions"), items: items };
    }

    function buildTaskActionsSection() {
        const items = [];
        if (!hasLauncherUrl) {
            return { id: "taskActions", header: i18n("Actions"), items: items };
        }

        // A stack anchor is not launchable: it gets its own entries instead of Launch.
        if (menu.isStack && menu.stackKnown && menu.stackActionHandler) {
            const id = menu.stackId;
            const handler = menu.stackActionHandler;
            items.push(createAction(i18n("Open Stack"), "document-open-folder", () => handler("open", id)));
            items.push(createAction(i18n("Rename Stack…"), "edit-rename", () => handler("rename", id)));
            items.push(createAction(i18n("Change Stack Icon…"), "preferences-desktop-icons", () => handler("icon", id)));
            items.push(createAction(i18n("Edit Stack…"), "document-edit", () => Plasmoid.editStack(id)));
        }
        if (!menu.isStack) {
            items.push(createAction(
                menu.isLauncher ? i18n("Launch") : i18n("Start New Instance"),
                "window-new",
                function() {
                    if (!menu.modelIndex && menu.launchFallback) {
                        menu.launchFallback();
                        return;
                    }
                    if (!menu.tasksModelRef || !menu.modelIndex) {
                        return;
                    }
                    if (menu.isLauncher) {
                        menu.tasksModelRef.requestActivate(menu.modelIndex);
                    } else {
                        menu.tasksModelRef.requestNewInstance(menu.modelIndex);
                    }
                }
            ));
        }

        if (menu.canLaunchOnDiscreteGpu && !menu.isStack) {
            const targetLauncher = menu.launcherUrl;
            items.push(createAction(i18n("Launch using Dedicated Graphics Card"), "speedometer", function() {
                if (Plasmoid && typeof Plasmoid.launchOnDiscreteGpu === "function") {
                    Plasmoid.launchOnDiscreteGpu(targetLauncher);
                }
            }));
        }

        if (menu.hasMultipleActivities && menu.tasksModelRef) {
            const host = activityPinSubMenuComponent.createObject(itemOwner, {
                icon: menu.isPinned ? "window-unpin" : "pin",
                text: i18n("Pin to Dock")
            });
            populateActivityPinSubMenu(host.subMenu);
            items.push(host);
        } else {
            items.push(createAction(
                menu.isPinned ? i18n("Unpin from Dock") : i18n("Pin to Dock"),
                menu.isPinned ? "window-unpin" : "pin",
                function() {
                    if (!menu.tasksModelRef || !menu.hasLauncherUrl) {
                        return;
                    }
                    if (menu.isPinned) {
                        menu.tasksModelRef.requestRemoveLauncher(menu.launcherUrl);
                    } else {
                        const urlToAdd = menu.launcherUrlFull.toString().length > 0
                            ? menu.launcherUrlFull
                            : menu.launcherUrl;
                        menu.tasksModelRef.requestAddLauncher(urlToAdd);
                    }
                }
            ));
        }

        return { id: "taskActions", header: i18n("Actions"), items: items };
    }

    function buildWindowSection() {
        const items = [];
        if (!menu.isWindow || menu.isGroupParent) {
            return { id: "window", header: i18n("Window"), items: items };
        }

        if (menu.isMinimizable) {
            items.push(createAction(
                menu.isMinimized ? i18n("Unminimize") : i18n("Minimize"),
                menu.isMinimized ? "window-restore" : "window-minimize",
                function() {
                    if (menu.tasksModelRef && menu.modelIndex) {
                        menu.tasksModelRef.requestToggleMinimized(menu.modelIndex);
                    }
                }
            ));
        }

        if (menu.isMaximizable) {
            items.push(createAction(
                menu.isMaximized ? i18n("Restore") : i18n("Maximize"),
                menu.isMaximized ? "window-restore" : "window-maximize",
                function() {
                    if (menu.tasksModelRef && menu.modelIndex) {
                        menu.tasksModelRef.requestToggleMaximized(menu.modelIndex);
                    }
                }
            ));
        }

        if (menu.virtualDesktopInfoRef && menu.virtualDesktopInfoRef.numberOfDesktops > 1) {
            const desktopHost = genericSubMenuComponent.createObject(itemOwner, {
                icon: "virtual-desktops",
                text: i18n("Move to Desktop")
            });
            populateVirtualDesktopSubMenu(desktopHost.subMenu);
            items.push(desktopHost);
        }

        if (menu.hasMultipleActivities && menu.tasksModelRef) {
            const actHost = genericSubMenuComponent.createObject(itemOwner, {
                icon: "activities",
                text: i18n("Show in Activities")
            });
            populateWindowActivitiesSubMenu(actHost.subMenu);
            items.push(actHost);
        }

        const moreHost = moreActionsSubMenuComponent.createObject(itemOwner);
        items.push(moreHost);

        return { id: "window", header: i18n("Window"), items: items };
    }

    function buildConfigSection() {
        const items = [];
        if (menu.canConfigureApplet) {
            items.push(createAction(
                i18n("Configure %1…", Plasmoid.title || i18n("Fluctus Dock")),
                "configure",
                function() {
                    if (Plasmoid && typeof Plasmoid.openConfigureDialog === "function") {
                        Plasmoid.openConfigureDialog();
                    }
                }
            ));
        }
        if (menu.canConfigurePanel) {
            items.push(createAction(
                i18n("Show Panel Configuration"),
                "document-edit",
                function() {
                    if (Plasmoid && typeof Plasmoid.togglePanelEditMode === "function") {
                        Plasmoid.togglePanelEditMode();
                    }
                }
            ));
        }
        return { id: "config", header: i18n("Dock & Panel"), items: items };
    }

    function buildCloseSection() {
        const items = [];
        if ((menu.isWindow || menu.isGroupParent) && menu.isClosable) {
            items.push(createAction(
                menu.isGroupParent ? i18n("Close All") : i18n("Close"),
                "window-close",
                function() {
                    if (menu.tasksModelRef && menu.modelIndex) {
                        menu.tasksModelRef.requestClose(menu.modelIndex);
                    }
                }
            ));
        }
        return { id: "close", header: "", items: items };
    }

    function populateVirtualDesktopSubMenu(subMenu) {
        const allItem = desktopItemComponent.createObject(itemOwner, {
            text: i18n("All Desktops"),
            checkable: true,
            checked: menu.isOnAllVirtualDesktops,
            desktopId: ""
        });
        subMenu.addMenuItem(allItem);
        subMenu.addMenuItem(separatorComponent.createObject(itemOwner));

        const names = virtualDesktopInfoRef.desktopNames || [];
        const ids = virtualDesktopInfoRef.desktopIds || [];
        for (let i = 0; i < ids.length; ++i) {
            const dId = ids[i];
            const onThis = !menu.isOnAllVirtualDesktops && menu.virtualDesktops && menu.virtualDesktops.indexOf(dId) >= 0;
            const dItem = desktopItemComponent.createObject(itemOwner, {
                text: names[i] || i18n("Desktop %1", i + 1),
                checkable: true,
                checked: onThis,
                desktopId: dId
            });
            subMenu.addMenuItem(dItem);
        }
    }

    function populateWindowActivitiesSubMenu(subMenu) {
        const currentActs = menu.activities || [];
        const onAll = currentActs.length === 0;

        const allItem = windowActivityItemComponent.createObject(itemOwner, {
            text: i18n("All Activities"),
            checkable: true,
            checked: onAll,
            activityId: ""
        });
        subMenu.addMenuItem(allItem);
        subMenu.addMenuItem(separatorComponent.createObject(itemOwner));

        const running = activityInfoRef.runningActivities() || [];
        for (let i = 0; i < running.length; ++i) {
            const actId = running[i];
            const onThis = !onAll && currentActs.indexOf(actId) >= 0;
            const aItem = windowActivityItemComponent.createObject(itemOwner, {
                text: activityInfoRef.activityName(actId) || actId,
                checkable: true,
                checked: onThis,
                activityId: actId
            });
            subMenu.addMenuItem(aItem);
        }
    }

    function populateActivityPinSubMenu(subMenu) {
        const pinnedActs = tasksModelRef.launcherActivities(launcherUrl) || [];
        const onAll = pinnedActs.indexOf(nullActivityUuid) >= 0;

        const allActItem = activityPinItemComponent.createObject(itemOwner, {
            text: i18n("On All Activities"),
            checkable: true,
            checked: onAll,
            activityId: nullActivityUuid
        });
        subMenu.addMenuItem(allActItem);
        subMenu.addMenuItem(separatorComponent.createObject(itemOwner));

        const running = activityInfoRef.runningActivities() || [];
        for (let i = 0; i < running.length; ++i) {
            const actId = running[i];
            const isChecked = onAll || pinnedActs.indexOf(actId) >= 0;
            const aItem = activityPinItemComponent.createObject(itemOwner, {
                text: activityInfoRef.activityName(actId) || actId,
                checkable: true,
                checked: isChecked,
                activityId: actId
            });
            subMenu.addMenuItem(aItem);
        }
    }

    function buildSectionById(sectionId) {
        switch (sectionId) {
        case "media":
            return buildMediaSection();
        case "recentFiles":
            return buildRecentFilesSection();
        case "jumpLists":
            return buildJumpListsSection();
        case "taskActions":
            return buildTaskActionsSection();
        case "window":
            return buildWindowSection();
        case "config":
            return buildConfigSection();
        case "close":
            return buildCloseSection();
        default:
            return { id: sectionId, header: "", items: [] };
        }
    }

    /// `delegateItem` is a dock tile, or an object with the same properties (an app in a stack
    /// that has no tile). `options`: `visualParent` (open there instead), `extraSection`, `launch`.
    function openForDelegate(delegateItem, options) {
        if (!delegateItem) {
            return;
        }
        const opts = options || {};
        visualParent = opts.visualParent || delegateItem;
        extraSection = opts.extraSection || null;
        launchFallback = opts.launch || null;
        modelIndex = delegateItem.modelIndex;
        appPid = delegateItem.appPid || 0;
        appName = delegateItem.appName || "";
        appId = delegateItem.appId || "";
        hasAudioStream = Boolean(delegateItem.hasAudioStream);
        isAudioMuted = Boolean(delegateItem.isAudioMuted);
        // An app in a stack without a dock tile is a stand-in object that lacks most of these.
        isLauncher = Boolean(delegateItem.isLauncher);
        isStack = Boolean(delegateItem.isStack);
        stackId = delegateItem.stackId || "";
        stackKnown = Boolean(delegateItem.stackKnown);
        isWindow = Boolean(delegateItem.isWindow);
        isGroupParent = Boolean(delegateItem.isGroupParent);
        isMinimized = Boolean(delegateItem.isMinimized);
        isMaximized = Boolean(delegateItem.isMaximized);
        isFullScreen = Boolean(delegateItem.isFullScreen);
        isKeepAbove = Boolean(delegateItem.isKeepAbove);
        isKeepBelow = Boolean(delegateItem.isKeepBelow);
        isClosable = Boolean(delegateItem.isClosable);
        isMinimizable = Boolean(delegateItem.isMinimizable);
        isMaximizable = Boolean(delegateItem.isMaximizable);
        isMovable = Boolean(delegateItem.isMovable);
        isResizable = Boolean(delegateItem.isResizable);
        isFullScreenable = Boolean(delegateItem.isFullScreenable);
        isOnAllVirtualDesktops = Boolean(delegateItem.isOnAllVirtualDesktops);
        virtualDesktops = delegateItem.virtualDesktops || [];
        activities = delegateItem.activities || [];
        launcherUrl = delegateItem.launcherUrl;
        launcherUrlFull = delegateItem.launcherUrlFull;
        mprisPlayer = resolveMprisPlayer();
        canLaunchOnDiscreteGpu = hasLauncherUrl && Boolean(Plasmoid)
            && typeof Plasmoid.canLaunchOnDiscreteGpu === "function"
            && Plasmoid.canLaunchOnDiscreteGpu(launcherUrl);
        canConfigureApplet = Boolean(Plasmoid)
            && typeof Plasmoid.canConfigureApplet === "function"
            && Plasmoid.canConfigureApplet();
        canConfigurePanel = Boolean(Plasmoid)
            && typeof Plasmoid.canConfigurePanel === "function"
            && Plasmoid.canConfigurePanel();

        clearAllDynamicItems();

        const enabledIds = effectiveEnabledSections();
        const nonEmpty = [];
        for (let i = 0; i < enabledIds.length; ++i) {
            const built = buildSectionById(enabledIds[i]);
            if (built.items.length > 0) {
                nonEmpty.push(built);
            }
        }
        if (extraSection && extraSection.items.length > 0) {
            // Before the dock's own section, so the app's actions stay together.
            const at = nonEmpty.findIndex(sec => sec.id === "config" || sec.id === "close");
            nonEmpty.splice(at < 0 ? nonEmpty.length : at, 0, {
                id: "extra",
                header: extraSection.header,
                items: extraSection.items.map(item => createAction(item.text, item.icon, item.callback))
            });
        }
        if (nonEmpty.length === 0) {
            return;
        }

        for (let i = 0; i < nonEmpty.length; ++i) {
            const sec = nonEmpty[i];
            if (menu.showSectionHeaders && sec.header && sec.header.length > 0) {
                addMenuItem(createSectionHeader(sec.header));
            } else if (i > 0) {
                addMenuItem(createSeparator());
            }
            for (let j = 0; j < sec.items.length; ++j) {
                addMenuItem(sec.items[j]);
            }
        }

        openRelative();
    }

    readonly property Component actionItemComponent: Component {
        PlasmaExtras.MenuItem {
            property var actionCallback: null
            onClicked: {
                if (typeof actionCallback === "function") {
                    actionCallback();
                }
            }
        }
    }

    readonly property Component separatorComponent: Component {
        PlasmaExtras.MenuItem {
            separator: true
        }
    }

    readonly property Component sectionHeaderComponent: Component {
        PlasmaExtras.MenuItem {
            separator: true
            section: true
        }
    }

    readonly property Component genericSubMenuComponent: Component {
        PlasmaExtras.MenuItem {
            id: hostItem
            readonly property PlasmaExtras.Menu subMenu: PlasmaExtras.Menu {
                visualParent: hostItem.action
            }
        }
    }

    readonly property Component activityPinSubMenuComponent: Component {
        PlasmaExtras.MenuItem {
            id: pinHostItem
            readonly property PlasmaExtras.Menu subMenu: PlasmaExtras.Menu {
                visualParent: pinHostItem.action
            }
        }
    }

    readonly property Component moreActionsSubMenuComponent: Component {
        PlasmaExtras.MenuItem {
            id: moreHostItem
            icon: "overflow-menu"
            text: i18n("More")

            readonly property PlasmaExtras.Menu subMenu: PlasmaExtras.Menu {
                visualParent: moreHostItem.action

                PlasmaExtras.MenuItem {
                    visible: menu.isMovable
                    icon: "transform-move"
                    text: i18n("Move")
                    onClicked: menu.tasksModelRef.requestMove(menu.modelIndex)
                }
                PlasmaExtras.MenuItem {
                    visible: menu.isResizable
                    icon: "transform-scale"
                    text: i18n("Resize")
                    onClicked: menu.tasksModelRef.requestResize(menu.modelIndex)
                }
                PlasmaExtras.MenuItem {
                    separator: true
                }
                PlasmaExtras.MenuItem {
                    checkable: true
                    checked: menu.isKeepAbove
                    icon: "window-keep-above"
                    text: i18n("Keep Above Others")
                    onClicked: menu.tasksModelRef.requestToggleKeepAbove(menu.modelIndex)
                }
                PlasmaExtras.MenuItem {
                    checkable: true
                    checked: menu.isKeepBelow
                    icon: "window-keep-below"
                    text: i18n("Keep Below Others")
                    onClicked: menu.tasksModelRef.requestToggleKeepBelow(menu.modelIndex)
                }
                PlasmaExtras.MenuItem {
                    visible: menu.isFullScreenable
                    checkable: true
                    checked: menu.isFullScreen
                    icon: "view-fullscreen"
                    text: i18n("Fullscreen")
                    onClicked: menu.tasksModelRef.requestToggleFullScreen(menu.modelIndex)
                }
            }
        }
    }

    readonly property Component desktopItemComponent: Component {
        PlasmaExtras.MenuItem {
            property var desktopId: ""
            onClicked: {
                if (!menu.tasksModelRef || !menu.modelIndex) {
                    return;
                }
                if (desktopId === "") {
                    menu.tasksModelRef.requestVirtualDesktops(menu.modelIndex, []);
                } else {
                    menu.tasksModelRef.requestVirtualDesktops(menu.modelIndex, [desktopId]);
                }
            }
        }
    }

    readonly property Component windowActivityItemComponent: Component {
        PlasmaExtras.MenuItem {
            property string activityId: ""
            onClicked: {
                if (!menu.tasksModelRef || !menu.modelIndex) {
                    return;
                }
                if (activityId === "") {
                    menu.tasksModelRef.requestActivities(menu.modelIndex, []);
                    return;
                }
                const current = (menu.activities || []).slice();
                const idx = current.indexOf(activityId);
                if (idx >= 0) {
                    current.splice(idx, 1);
                    if (current.length > 0) {
                        menu.tasksModelRef.requestActivities(menu.modelIndex, current);
                    }
                } else {
                    current.push(activityId);
                    menu.tasksModelRef.requestActivities(menu.modelIndex, current);
                }
            }
        }
    }

    readonly property Component activityPinItemComponent: Component {
        PlasmaExtras.MenuItem {
            property string activityId: ""
            onClicked: {
                if (!menu.tasksModelRef || !menu.hasLauncherUrl) {
                    return;
                }
                const urlToAdd = menu.launcherUrlFull.toString().length > 0
                    ? menu.launcherUrlFull
                    : menu.launcherUrl;
                if (activityId === menu.nullActivityUuid) {
                    const pinnedActs = menu.tasksModelRef.launcherActivities(menu.launcherUrl) || [];
                    if (pinnedActs.indexOf(menu.nullActivityUuid) >= 0) {
                        menu.tasksModelRef.requestRemoveLauncher(menu.launcherUrl);
                    } else {
                        menu.tasksModelRef.requestAddLauncher(urlToAdd);
                    }
                } else {
                    const pinnedActs = menu.tasksModelRef.launcherActivities(menu.launcherUrl) || [];
                    if (pinnedActs.indexOf(activityId) >= 0) {
                        menu.tasksModelRef.requestRemoveLauncherFromActivity(menu.launcherUrl, activityId);
                    } else {
                        menu.tasksModelRef.requestAddLauncherToActivity(urlToAdd, activityId);
                    }
                }
            }
        }
    }
}
