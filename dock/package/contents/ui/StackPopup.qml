// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasmoid

// The popup of a stack tile: StackGrid in a PlasmaCore.Dialog above (or beside) the dock. Same
// dialog and backdrop pattern as GroupDialog: Plasma's theme background by default, and the
// Liquid Glass backdrop when `rootRef.popupLiquidGlassEnabled`. It reads only the delegate's
// `stackId` and uses the delegate as the visual parent; nothing of the delegate's layout.
PlasmaCore.Dialog {
    id: stackPopup

    property var rootRef
    property real durationFactor: 1.0
    /// Duration (ms) of the open slide/fade (0 = instant).
    property int slideDurationMs: 160

    property string stackId: ""
    property string stackTitle: ""
    property var appsModel: null
    readonly property bool useLiquidGlass: Boolean(rootRef && rootRef.popupLiquidGlassEnabled)

    type: PlasmaCore.Dialog.AppletPopup
    location: Plasmoid.location
    floating: useLiquidGlass ? 0 : Kirigami.Units.smallSpacing
    backgroundHints: useLiquidGlass ? PlasmaCore.Dialog.NoBackground : PlasmaCore.Dialog.StandardBackground
    // Click outside closes.
    hideOnWindowDeactivate: true

    Component.onCompleted: {
        // Its own applet slot: the group popup owns setPopupWindow's single slot (hover tracking).
        // This one only keeps KWin's fixed-duration Sliding Popups effect off, so our own slide
        // honours slideDurationMs (including 0 = instant).
        if (Plasmoid && typeof Plasmoid.setStackPopupWindow === "function") {
            Plasmoid.setStackPopupWindow(stackPopup);
        }
    }

    /// Opens for a stack tile delegate, or closes when that tile's popup is already open.
    function toggleForDelegate(delegateItem) {
        if (!delegateItem || !delegateItem.isStack) {
            return;
        }
        if (visible && stackId === delegateItem.stackId) {
            closePopup();
            return;
        }
        // Pressing the tile deactivates the popup, which hides it before the click arrives; that
        // click is the tile's "close", so it must not reopen the popup it just closed.
        if (!visible && stackId === delegateItem.stackId && closedByDeactivate
                && Date.now() - lastHiddenMs < reopenGuardMs) {
            return;
        }
        openForDelegate(delegateItem);
    }

    function openForDelegate(delegateItem) {
        const info = Plasmoid.stackInfo(delegateItem.stackId);
        stackId = delegateItem.stackId;
        stackTitle = info && info.name ? info.name : "";
        appsModel = Plasmoid.stackAppsModel(delegateItem.stackId);
        visualParent = delegateItem;
        closedByDeactivate = false;
        visible = true;
        // The window must be shown before it can take activation; without it Esc and
        // click-outside (hideOnWindowDeactivate) never fire. Same as GroupDialog's pinned mode.
        Qt.callLater(activateAndFocus);
    }

    function activateAndFocus() {
        if (!visible) {
            return;
        }
        requestActivate();
        contentRoot.forceActiveFocus();
    }

    function closePopup() {
        explicitClose = true;
        visible = false;
    }

    // Set when closePopup() hid the popup; otherwise a hide came from losing activation.
    property bool explicitClose: false
    property bool closedByDeactivate: false
    property double lastHiddenMs: 0
    readonly property int reopenGuardMs: 400

    onVisibleChanged: {
        if (!visible) {
            closedByDeactivate = !explicitClose;
            explicitClose = false;
            lastHiddenMs = Date.now();
        }
        if (visible) {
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
            appsModel = null;
        }
    }

    mainItem: Item {
        id: contentRoot
        readonly property int edge: stackPopup.rootRef ? stackPopup.rootRef.dockEdge : 0
        readonly property int runway: stackPopup.useLiquidGlass ? 14 : 0
        readonly property int padLeft: edge === 2 ? runway : 0
        readonly property int padRight: edge === 3 ? runway : 0
        readonly property int padTop: edge === 1 ? runway : 0
        readonly property int padBottom: edge === 0 ? runway : 0
        implicitWidth: grid.implicitWidth + padLeft + padRight
        implicitHeight: grid.implicitHeight + padTop + padBottom
        Layout.minimumWidth: implicitWidth
        Layout.maximumWidth: implicitWidth
        Layout.minimumHeight: implicitHeight
        Layout.maximumHeight: implicitHeight

        focus: true
        Keys.onEscapePressed: stackPopup.closePopup()

        Item {
            id: cardHost
            x: contentRoot.padLeft
            y: contentRoot.padTop
            width: grid.implicitWidth
            height: grid.implicitHeight
            transformOrigin: Item.Center
            transform: Translate { id: slideTranslate }

            ParallelAnimation {
                id: openAnim
                readonly property int slideMs: Math.max(1, Math.round(stackPopup.slideDurationMs * stackPopup.durationFactor))
                readonly property int fadeMs: Math.max(1, Math.round(stackPopup.slideDurationMs * 0.75 * stackPopup.durationFactor))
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
                anchors.fill: parent
                glassEnabled: stackPopup.useLiquidGlass && stackPopup.visible
                glassParameters: stackPopup.rootRef ? (stackPopup.rootRef.popupGlassParameters || ({})) : ({})
                cornerRadius: Math.min(18, Math.max(12, Plasmoid.configuration.pillCornerRadius))
                windowType: "tooltip"
            }

            StackGrid {
                id: grid
                anchors.fill: parent
                title: stackPopup.stackTitle
                model: stackPopup.appsModel
                open: stackPopup.visible

                onLaunchRequested: row => {
                    const storageId = stackPopup.appsModel ? stackPopup.appsModel.storageIdAt(row) : "";
                    if (storageId.length > 0 && Plasmoid.launchStackApp(stackPopup.stackId, storageId)) {
                        stackPopup.closePopup();
                    }
                }
                onRemoveRequested: storageId => Plasmoid.removeAppFromStack(stackPopup.stackId, storageId)
            }
        }
    }
}
