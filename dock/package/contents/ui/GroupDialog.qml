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

    // ── Tunable timing & dismissal constants ─────────────────────────────────
    /// Delay (ms) before opening when hovering a grouped dock icon.
    readonly property int hoverOpenDelayMs: 250
    /// Grace delay (ms) before closing in hover mode after pointer leaves icon & popup.
    readonly property int hoverLeaveDismissMs: 450
    /// Generous grace delay (ms) before closing in click-pinned mode after pointer leaves.
    readonly property int pinnedLeaveDismissMs: 2200
    /// Polling interval (ms) for far-away cursor checks while pinned and unhovered (0% when idle).
    readonly property int distancePollIntervalMs: 100
    /// Fraction of screen height beyond which a pinned popup dismisses immediately.
    readonly property real farAwayScreenFraction: 0.35
    /// Minimum logical pixel distance for instant far-away dismissal.
    readonly property real farAwayMinDistancePx: 300

    property var rootRef
    property var tasksModelRef
    property var ownerDelegate: null
    property var pendingHoverDelegate: null
    property string groupTitle: ""
    property var groupIcon
    property int groupCount: 0

    property int parentRow: -1
    property string highlightedWinId: ""
    property bool pinned: false
    property bool suppressDeactivateClose: false
    property bool ownerHovered: false
    readonly property bool popupHovered: Boolean(Plasmoid && Plasmoid.popupWindowHovered)
    property point anchorCursorPos: Qt.point(0, 0)
    property bool hasAnchorCursorPos: false

    Component.onCompleted: {
        if (Plasmoid && typeof Plasmoid.setPopupWindow === "function") {
            Plasmoid.setPopupWindow(groupDialog);
        }
    }

    onPopupHoveredChanged: {
        if (!popupHovered) {
            recordCursorAnchor();
        }
        updateDismissState();
    }

    readonly property int childWindowCount: windowGroup.count
    readonly property bool usePreviewCards: Plasmoid.configuration.showWindowPreviews
        && childWindowCount > 0
        && childWindowCount <= 5

    // Tooltip window role ensures KWin's HighlightWindow effect does not fade out this popup.
    type: PlasmaCore.Dialog.Tooltip
    location: Plasmoid.location
    floating: Kirigami.Units.smallSpacing
    hideOnWindowDeactivate: pinned && !suppressDeactivateClose

    onVisibleChanged: {
        if (!visible) {
            clearWindowHighlight();
            dismissTimer.stop();
            deactivateSuppressTimer.stop();
            suppressDeactivateClose = false;
            if (rootRef && rootRef.activeInteractiveTooltipOwner === ownerDelegate) {
                rootRef.activeInteractiveTooltipOwner = null;
                rootRef.clearTooltipSwitchLock();
            }
            ownerDelegate = null;
            ownerHovered = false;
            pinned = false;
            hasAnchorCursorPos = false;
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

    function recordCursorAnchor() {
        if (Plasmoid && typeof Plasmoid.cursorPos === "function") {
            anchorCursorPos = Plasmoid.cursorPos();
            hasAnchorCursorPos = true;
        }
    }

    function updateDismissState() {
        if (!visible) {
            dismissTimer.stop();
            return;
        }
        if (popupHovered || ownerHovered) {
            dismissTimer.stop();
            return;
        }
        dismissTimer.interval = pinned ? pinnedLeaveDismissMs : hoverLeaveDismissMs;
        dismissTimer.restart();
    }

    function distanceToPopupRect(pt) {
        const dx = pt.x < x ? (x - pt.x) : (pt.x > x + width ? (pt.x - (x + width)) : 0);
        const dy = pt.y < y ? (y - pt.y) : (pt.y > y + height ? (pt.y - (y + height)) : 0);
        return Math.hypot(dx, dy);
    }

    function checkFarAwayDismiss() {
        if (!visible || !pinned || popupHovered || ownerHovered || !hasAnchorCursorPos) {
            return;
        }
        if (!Plasmoid || typeof Plasmoid.cursorPos !== "function") {
            return;
        }
        const curr = Plasmoid.cursorPos();
        const screenH = (Plasmoid.screenGeometry && Plasmoid.screenGeometry.height > 0)
            ? Plasmoid.screenGeometry.height
            : 1080;
        const threshold = Math.max(farAwayMinDistancePx, screenH * farAwayScreenFraction);

        // Prefer distance to the popup's screen rect when coordinates share the same space
        // (verified by anchorCursorPos being near the popup); otherwise use delta from anchor.
        const hasValidRect = width > 0 && height > 0 && (x !== 0 || y !== 0);
        const dist = (hasValidRect && distanceToPopupRect(anchorCursorPos) < 160)
            ? distanceToPopupRect(curr)
            : Math.hypot(curr.x - anchorCursorPos.x, curr.y - anchorCursorPos.y);

        if (dist >= threshold) {
            closePopup();
        }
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

    function scheduleHoverOpen(delegateItem) {
        if (!delegateItem || !delegateItem.isGroupedTask) {
            return;
        }
        if (visible && ownerDelegate === delegateItem) {
            ownerHovered = true;
            hoverOpenTimer.stop();
            pendingHoverDelegate = null;
            updateDismissState();
            return;
        }
        pendingHoverDelegate = delegateItem;
        if (visible) {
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
            ownerHovered = false;
            recordCursorAnchor();
            updateDismissState();
        }
    }

    function notifyDockExited() {
        hoverOpenTimer.stop();
        pendingHoverDelegate = null;
        if (visible && ownerHovered) {
            ownerHovered = false;
            recordCursorAnchor();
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
                recordCursorAnchor();
                updateDismissState();
                return;
            }
            // Already open from hover: promote in-place to pinned mode (zero flash / geometry jump).
            pinned = true;
            dismissTimer.stop();
            recordCursorAnchor();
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

        ownerDelegate = delegateItem;
        visualParent = delegateItem;
        groupTitle = delegateItem.appName || delegateItem.displayTitle;
        groupIcon = delegateItem.decorationIcon;
        groupCount = delegateItem.childCount || 0;
        pinned = shouldPin;
        ownerHovered = Boolean(delegateItem.containsPointer);

        // Enable windowGroup before showing so implicitWidth/implicitHeight are already final
        // when Dialog computes its initial geometry and Wayland popup position.
        parentRow = delegateItem.taskIndex;
        visible = true;
        recordCursorAnchor();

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
        implicitWidth: Math.max(280, mainColumn.implicitWidth + Kirigami.Units.largeSpacing * 2)
        implicitHeight: mainColumn.implicitHeight + Kirigami.Units.largeSpacing * 2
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
            interval: groupDialog.pinned ? groupDialog.pinnedLeaveDismissMs : groupDialog.hoverLeaveDismissMs
            repeat: false
            onTriggered: {
                if (!groupDialog.popupHovered && !groupDialog.ownerHovered) {
                    groupDialog.closePopup();
                }
            }
        }

        Timer {
            id: distancePollTimer
            interval: groupDialog.distancePollIntervalMs
            repeat: true
            running: groupDialog.visible && groupDialog.pinned && !groupDialog.popupHovered && !groupDialog.ownerHovered
            onTriggered: groupDialog.checkFarAwayDismiss()
        }

        Timer {
            id: deactivateSuppressTimer
            interval: 250
            repeat: false
            onTriggered: groupDialog.suppressDeactivateClose = false
        }

        ColumnLayout {
            id: mainColumn
            anchors.fill: parent
            anchors.margins: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.smallSpacing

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
                                    Behavior on opacity { NumberAnimation { duration: 100 } }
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
                                radius: Math.max(2, Kirigami.Units.cornerRadius - 2)
                                color: Qt.rgba(0, 0, 0, 0.28)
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

                                Kirigami.Icon {
                                    anchors.centerIn: parent
                                    width: Kirigami.Units.iconSizes.large
                                    height: width
                                    source: cardDelegate.model.decoration
                                    visible: !cardPipeWireLoader.item || !cardPipeWireLoader.item.ready
                                    opacity: 0.75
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
                                Behavior on opacity { NumberAnimation { duration: 100 } }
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
