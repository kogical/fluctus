import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PlasmaComponents3
import org.kde.plasma.plasmoid
import org.kde.pipewire as PipeWire
import org.kde.taskmanager as TaskManager
import org.kde.plasma.private.mpris as Mpris

// Rich Plasma tooltip with live PipeWire window previews (single window OR grouped windows)
// and MPRIS media controls.
Item {
    id: toolTipRoot

    property var tasksModelRef
    property var modelIndex
    /// Top-level TasksModel row (used to read a group's windows fresh).
    property int taskIndex: -1
    property string displayTitle: ""
    property string appName: ""
    property string genericName: ""
    property var decorationIcon
    property bool isWindow: false
    property bool isGroupParent: false
    property int childCount: 0
    property var winIdList: []
    property string appId: ""
    property int appPid: 0
    property url launcherUrl
    property url launcherUrlFull
    property bool smartProgressVisible: false
    property real smartProgress: 0.0
    /// Latched true after a progress job finishes while the tooltip stays open, preventing
    /// any mid-ripple shrink back to compact launcher size.
    property bool progressRecentlyCompleted: false
    property var mprisModelRef
    property int mprisRevision: 0
    property bool showPreview: true
    property bool highlightWindows: true
    property real durationFactor: 1.0
    property bool liquidGlass: false
    property string highlightedWinId: ""

    signal launcherActivated()

    readonly property string primaryWinId: (winIdList && winIdList.length > 0) ? String(winIdList[0]) : ""
    readonly property bool isGroup: isGroupParent && childCount > 1
    readonly property bool canShowSingleThumbnail: showPreview && isWindow && !isGroup
    readonly property bool canShowGroupCards: isGroup && Boolean(tasksModelRef) && taskIndex >= 0
    readonly property bool showGroupCards: canShowGroupCards && showPreview && childCount <= 4

    function highlightWindow(winId) {
        if (!highlightWindows || !Plasmoid || typeof Plasmoid.highlightWindows !== "function") {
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

    Connections {
        target: toolTipRoot.Window.window
        function onVisibleChanged() {
            if (!toolTipRoot.Window.window || !toolTipRoot.Window.window.visible) {
                toolTipRoot.clearWindowHighlight();
            }
        }
    }

    Component.onDestruction: clearWindowHighlight()

    function cleanWindowTitle(rawTitle) {
        const title = String(rawTitle || "").trim();
        const app = String(appName || "").trim();
        if (!title) {
            return app || displayTitle;
        }
        if (app.length > 0) {
            const suffixes = [" — " + app, " - " + app, " – " + app];
            for (let i = 0; i < suffixes.length; ++i) {
                if (title.endsWith(suffixes[i]) && title.length > suffixes[i].length) {
                    return title.slice(0, title.length - suffixes[i].length).trim();
                }
            }
        }
        return title;
    }

    TaskGroupWindows {
        id: groupChildModel
        tasksModel: toolTipRoot.tasksModelRef
        row: toolTipRoot.taskIndex
        enabled: toolTipRoot.canShowGroupCards
    }

    readonly property var mprisPlayer: {
        void(toolTipRoot.mprisRevision);
        if (!toolTipRoot.mprisModelRef) {
            return null;
        }
        const urlStr = toolTipRoot.launcherUrl ? toolTipRoot.launcherUrl.toString() : "";
        if (urlStr.length > 0 || toolTipRoot.appPid > 0) {
            const direct = toolTipRoot.mprisModelRef.playerForLauncherUrl(toolTipRoot.launcherUrl, toolTipRoot.appPid);
            if (direct) {
                return direct;
            }
        }
        const fullStr = toolTipRoot.launcherUrlFull ? toolTipRoot.launcherUrlFull.toString() : "";
        if (fullStr.length > 0 && fullStr !== urlStr) {
            const byFull = toolTipRoot.mprisModelRef.playerForLauncherUrl(toolTipRoot.launcherUrlFull, toolTipRoot.appPid);
            if (byFull) {
                return byFull;
            }
        }
        if (toolTipRoot.appId && toolTipRoot.appId.length > 0) {
            const idWithExt = toolTipRoot.appId.endsWith(".desktop") ? toolTipRoot.appId : (toolTipRoot.appId + ".desktop");
            const byAppId = toolTipRoot.mprisModelRef.playerForLauncherUrl("applications:" + idWithExt, toolTipRoot.appPid);
            if (byAppId) {
                return byAppId;
            }
        }
        return null;
    }

    readonly property bool hasMpris: Boolean(mprisPlayer && mprisPlayer.canControl)
    readonly property string mprisTrack: hasMpris ? String(mprisPlayer.track || "") : ""
    readonly property string mprisArtist: hasMpris ? String(mprisPlayer.artist || "") : ""
    readonly property string mprisArtUrl: hasMpris ? String(mprisPlayer.artUrl || "") : ""
    readonly property bool mprisPlaying: hasMpris && mprisPlayer.playbackStatus === Mpris.PlaybackStatus.Playing

    readonly property string primaryTitle: toolTipRoot.appName.length > 0 ? toolTipRoot.appName : toolTipRoot.displayTitle
    readonly property string subtitleText: {
        if (toolTipRoot.isGroup) {
            return i18np("%1 window open", "%1 windows open", toolTipRoot.childCount);
        }
        if (!toolTipRoot.isWindow && toolTipRoot.genericName.length > 0 && toolTipRoot.genericName !== primaryTitle) {
            return toolTipRoot.genericName;
        }
        if (toolTipRoot.displayTitle.length > 0 && toolTipRoot.displayTitle !== toolTipRoot.appName) {
            return toolTipRoot.cleanWindowTitle(toolTipRoot.displayTitle);
        }
        if (toolTipRoot.genericName.length > 0 && toolTipRoot.genericName !== primaryTitle) {
            return toolTipRoot.genericName;
        }
        return "";
    }

    readonly property bool showProgressRow: toolTipRoot.smartProgressVisible || toolTipRoot.progressRecentlyCompleted
    readonly property bool hasFooterContent: toolTipRoot.showProgressRow || toolTipRoot.hasMpris
    readonly property bool isCompactLauncherTip: !toolTipRoot.isWindow && !toolTipRoot.isGroupParent && !toolTipRoot.hasFooterContent
    readonly property int contentPadding: liquidGlass
        ? (Kirigami.Units.largeSpacing + Kirigami.Units.mediumSpacing)
        : Kirigami.Units.largeSpacing
    readonly property real lockedRichWidth: 288

    TextMetrics {
        id: titleMetrics
        font.family: Kirigami.Theme.defaultFont.family
        font.pointSize: Kirigami.Theme.defaultFont.pointSize
        font.bold: true
        text: toolTipRoot.primaryTitle
    }

    TextMetrics {
        id: subtitleMetrics
        font.family: Kirigami.Theme.smallFont.family
        font.pointSize: Kirigami.Theme.smallFont.pointSize
        text: toolTipRoot.subtitleText
    }

    // Closed idle launchers shrink snugly to their centered icon + title/subtitle; rich cards
    // (window previews, media players, progress bars) use the crisp 288px card width.
    readonly property real compactHeaderNaturalWidth: Kirigami.Units.iconSizes.smallMedium
        + Kirigami.Units.smallSpacing
        + Math.max(titleMetrics.advanceWidth, toolTipRoot.subtitleText.length > 0 ? subtitleMetrics.advanceWidth : 0)
    readonly property real compactLauncherWidth: Math.max(
        152,
        Math.min(232, Math.ceil(compactHeaderNaturalWidth) + contentPadding * 2 + 16)
    )
    // Computed synchronously from TextMetrics so opening a closed launcher right after a
    // tall window preview never inherits a stale unpolished ColumnLayout height on frame 0.
    readonly property real compactLauncherHeight: Math.ceil(Math.max(
        Kirigami.Units.iconSizes.smallMedium,
        titleMetrics.height + (toolTipRoot.subtitleText.length > 0 ? subtitleMetrics.height : 0)
    )) + contentPadding * 2
    readonly property real previewFrameWidth: Math.max(160, lockedRichWidth - contentPadding * 2)
    readonly property real pipeWireAspect: (singlePipeWireLoader.item
            && singlePipeWireLoader.item.ready
            && singlePipeWireLoader.item.streamSize
            && singlePipeWireLoader.item.streamSize.width > 0
            && singlePipeWireLoader.item.streamSize.height > 0)
        ? (singlePipeWireLoader.item.streamSize.width / singlePipeWireLoader.item.streamSize.height)
        : (16.0 / 9.0)
    readonly property int previewPreferredHeight: Math.round(
        Math.max(104, Math.min(172, previewFrameWidth / Math.max(0.9, Math.min(2.5, pipeWireAspect))))
    )

    implicitWidth: toolTipRoot.canShowGroupCards
        ? Math.max(220, Math.min(960, mainColumn.implicitWidth + contentPadding * 2))
        : (toolTipRoot.isCompactLauncherTip ? compactLauncherWidth : lockedRichWidth)
    implicitHeight: toolTipRoot.isCompactLauncherTip
        ? compactLauncherHeight
        : (mainColumn.implicitHeight + contentPadding * 2)
    // The tooltip dialog follows these (not the implicit size) after it first appears, so
    // pinning them lets it grow/shrink cleanly whenever content changes.
    Layout.minimumWidth: implicitWidth
    Layout.maximumWidth: implicitWidth
    Layout.minimumHeight: implicitHeight
    Layout.maximumHeight: implicitHeight

    // Clicking anywhere on a closed-app launcher tooltip launches the app directly.
    MouseArea {
        id: launcherClickArea
        anchors.fill: parent
        enabled: !toolTipRoot.isWindow && !toolTipRoot.isGroupParent
        visible: enabled
        cursorShape: Qt.PointingHandCursor
        onClicked: {
            if (!toolTipRoot.tasksModelRef || toolTipRoot.taskIndex < 0
                    || toolTipRoot.taskIndex >= toolTipRoot.tasksModelRef.count) {
                return;
            }
            const idx = toolTipRoot.tasksModelRef.makeModelIndex(toolTipRoot.taskIndex);
            toolTipRoot.tasksModelRef.requestActivate(idx);
            toolTipRoot.launcherActivated();
        }
    }

    ColumnLayout {
        id: mainColumn
        anchors.fill: parent
        anchors.margins: toolTipRoot.contentPadding
        spacing: Kirigami.Units.smallSpacing

        // Header: icon + title + subtitle / count + close button
        // Centered horizontally on closed idle launchers so the compact pill feels balanced.
        RowLayout {
            readonly property real maxHeaderWidth: Math.max(80, toolTipRoot.implicitWidth - toolTipRoot.contentPadding * 2)
            Layout.fillWidth: !toolTipRoot.isCompactLauncherTip
            Layout.alignment: toolTipRoot.isCompactLauncherTip ? Qt.AlignHCenter : Qt.AlignLeft
            Layout.maximumWidth: maxHeaderWidth
            spacing: Kirigami.Units.smallSpacing

            Kirigami.Icon {
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                source: toolTipRoot.decorationIcon
            }

            ColumnLayout {
                Layout.fillWidth: !toolTipRoot.isCompactLauncherTip
                Layout.maximumWidth: Math.max(40, parent.maxHeaderWidth - Kirigami.Units.iconSizes.smallMedium - Kirigami.Units.smallSpacing)
                spacing: 0

                PlasmaComponents3.Label {
                    Layout.fillWidth: !toolTipRoot.isCompactLauncherTip
                    Layout.maximumWidth: parent.Layout.maximumWidth
                    text: toolTipRoot.primaryTitle
                    font.bold: true
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }

                PlasmaComponents3.Label {
                    Layout.fillWidth: !toolTipRoot.isCompactLauncherTip
                    Layout.maximumWidth: parent.Layout.maximumWidth
                    visible: toolTipRoot.subtitleText.length > 0
                    text: toolTipRoot.subtitleText
                    opacity: 0.72
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }
            }

            PlasmaComponents3.ToolButton {
                visible: (toolTipRoot.isWindow || toolTipRoot.isGroupParent) && !toolTipRoot.canShowGroupCards
                icon.name: "window-close-symbolic"
                display: PlasmaComponents3.AbstractButton.IconOnly
                flat: true
                implicitWidth: Kirigami.Units.iconSizes.smallMedium + 6
                implicitHeight: Kirigami.Units.iconSizes.smallMedium + 6
                onClicked: {
                    if (toolTipRoot.tasksModelRef && toolTipRoot.modelIndex) {
                        toolTipRoot.tasksModelRef.requestClose(toolTipRoot.modelIndex);
                    }
                }
            }
        }

        // Grouped windows: side-by-side live PipeWire preview cards (<= 4) or compact rows
        RowLayout {
            visible: toolTipRoot.showGroupCards
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Repeater {
                model: toolTipRoot.showGroupCards ? groupChildModel.count : 0

                delegate: Rectangle {
                    id: groupCard
                    required property int index
                    readonly property var model: groupChildModel.windows[index] || ({})

                    readonly property string winUuid: (model.WinIdList && model.WinIdList.length > 0)
                        ? String(model.WinIdList[0])
                        : ""
                    readonly property bool isActiveWin: Boolean(model.IsActive)
                    readonly property bool isMinWin: Boolean(model.IsMinimized)
                    readonly property bool cardHovered: groupCardMouseArea.containsMouse || groupCardClose.hovered

                    onCardHoveredChanged: {
                        if (cardHovered) {
                            toolTipRoot.highlightWindow(winUuid);
                        } else {
                            toolTipRoot.clearWindowHighlight(winUuid);
                        }
                    }

                    Layout.preferredWidth: 200
                    Layout.preferredHeight: 146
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
                        id: groupCardMouseArea
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: function(mouse) {
                            if (!toolTipRoot.tasksModelRef) {
                                return;
                            }
                            toolTipRoot.clearWindowHighlight();
                            const idx = groupChildModel.modelIndex(groupCard.index);
                            if (mouse.button === Qt.MiddleButton) {
                                toolTipRoot.tasksModelRef.requestClose(idx);
                            } else {
                                toolTipRoot.tasksModelRef.requestActivate(idx);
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
                                text: toolTipRoot.cleanWindowTitle(groupCard.model.display)
                                font.bold: groupCard.isActiveWin
                                font.pointSize: Kirigami.Theme.smallFont.pointSize
                                elide: Text.ElideRight
                                maximumLineCount: 1
                                opacity: groupCard.isMinWin ? 0.6 : 1.0
                            }

                            PlasmaComponents3.ToolButton {
                                id: groupCardClose
                                icon.name: "window-close-symbolic"
                                display: PlasmaComponents3.AbstractButton.IconOnly
                                flat: true
                                implicitWidth: 20
                                implicitHeight: 20
                                opacity: groupCard.cardHovered ? 1.0 : 0.45
                                Behavior on opacity { NumberAnimation { duration: 100 } }
                                onClicked: {
                                    if (!toolTipRoot.tasksModelRef) {
                                        return;
                                    }
                                    toolTipRoot.clearWindowHighlight();
                                    const idx = groupChildModel.modelIndex(groupCard.index);
                                    toolTipRoot.tasksModelRef.requestClose(idx);
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: toolTipRoot.liquidGlass ? 8 : Math.max(2, Kirigami.Units.cornerRadius - 2)
                            color: Qt.rgba(0, 0, 0, toolTipRoot.liquidGlass ? 0.22 : 0.28)
                            border.width: toolTipRoot.liquidGlass ? 1 : 0
                            border.color: Qt.rgba(1, 1, 1, 0.10)
                            clip: true

                            Loader {
                                id: groupPipeWireLoader
                                anchors.fill: parent
                                active: toolTipRoot.Window.window !== null
                                    && toolTipRoot.Window.window.visible
                                    && toolTipRoot.showPreview
                                    && groupCard.winUuid.length > 0
                                sourceComponent: PipeWire.PipeWireSourceItem {
                                    anchors.fill: parent
                                    nodeId: groupScreencast.nodeId

                                    TaskManager.ScreencastingRequest {
                                        id: groupScreencast
                                        uuid: groupCard.winUuid
                                    }
                                }
                            }

                            ThumbnailShimmer {
                                anchors.fill: parent
                                active: !groupPipeWireLoader.item || !groupPipeWireLoader.item.ready
                                iconSource: groupCard.model.decoration
                                durationFactor: toolTipRoot.durationFactor
                            }
                        }
                    }
                }
            }
        }

        // Grouped windows fallback list (when previews disabled or > 4 windows)
        ColumnLayout {
            visible: toolTipRoot.canShowGroupCards && !toolTipRoot.showGroupCards
            Layout.fillWidth: true
            spacing: 2

            Repeater {
                model: (toolTipRoot.canShowGroupCards && !toolTipRoot.showGroupCards) ? groupChildModel.count : 0

                delegate: PlasmaComponents3.ItemDelegate {
                    id: groupRow
                    required property int index
                    readonly property var model: groupChildModel.windows[index] || ({})
                    readonly property string winUuid: (model.WinIdList && model.WinIdList.length > 0)
                        ? String(model.WinIdList[0])
                        : ""

                    onHoveredChanged: {
                        if (hovered) {
                            toolTipRoot.highlightWindow(winUuid);
                        } else {
                            toolTipRoot.clearWindowHighlight(winUuid);
                        }
                    }

                    Layout.fillWidth: true
                    highlighted: Boolean(model.IsActive)
                    contentItem: RowLayout {
                        spacing: Kirigami.Units.smallSpacing
                        PlasmaComponents3.Label {
                            Layout.fillWidth: true
                            text: toolTipRoot.cleanWindowTitle(groupRow.model.display)
                            font.bold: Boolean(groupRow.model.IsActive)
                            elide: Text.ElideRight
                            maximumLineCount: 1
                            opacity: groupRow.model.IsMinimized ? 0.6 : 1.0
                        }
                        PlasmaComponents3.ToolButton {
                            icon.name: "window-close-symbolic"
                            display: PlasmaComponents3.AbstractButton.IconOnly
                            flat: true
                            implicitWidth: 20
                            implicitHeight: 20
                            onClicked: {
                                toolTipRoot.clearWindowHighlight();
                                const idx = groupChildModel.modelIndex(groupRow.index);
                                toolTipRoot.tasksModelRef.requestClose(idx);
                            }
                        }
                    }
                    onClicked: {
                        toolTipRoot.clearWindowHighlight();
                        const idx = groupChildModel.modelIndex(groupRow.index);
                        toolTipRoot.tasksModelRef.requestActivate(idx);
                    }
                }
            }
        }

        // Single-window live PipeWire preview sized tightly to the window's live aspect ratio
        Rectangle {
            id: thumbnailContainer
            visible: toolTipRoot.canShowSingleThumbnail
            Layout.fillWidth: true
            Layout.preferredHeight: toolTipRoot.previewPreferredHeight
            Layout.minimumHeight: toolTipRoot.previewPreferredHeight
            Layout.maximumHeight: toolTipRoot.previewPreferredHeight
            radius: toolTipRoot.liquidGlass ? 8 : Math.max(2, Kirigami.Units.cornerRadius - 2)
            color: Qt.rgba(0, 0, 0, toolTipRoot.liquidGlass ? 0.22 : 0.28)
            border.width: toolTipRoot.liquidGlass ? 1 : 0
            border.color: Qt.rgba(1, 1, 1, 0.10)
            clip: true

            Loader {
                id: singlePipeWireLoader
                anchors.fill: parent
                active: toolTipRoot.Window.window !== null
                    && toolTipRoot.Window.window.visible
                    && toolTipRoot.canShowSingleThumbnail
                    && toolTipRoot.primaryWinId.length > 0
                sourceComponent: PipeWire.PipeWireSourceItem {
                    anchors.fill: parent
                    nodeId: screencastRequest.nodeId

                    TaskManager.ScreencastingRequest {
                        id: screencastRequest
                        uuid: toolTipRoot.primaryWinId
                    }
                }
            }

            ThumbnailShimmer {
                anchors.fill: parent
                active: !singlePipeWireLoader.item || !singlePipeWireLoader.item.ready
                iconSource: toolTipRoot.decorationIcon
                durationFactor: toolTipRoot.durationFactor
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onContainsMouseChanged: {
                    if (containsMouse) {
                        toolTipRoot.highlightWindow(toolTipRoot.primaryWinId);
                    } else {
                        toolTipRoot.clearWindowHighlight(toolTipRoot.primaryWinId);
                    }
                }
                onClicked: {
                    toolTipRoot.clearWindowHighlight();
                    if (toolTipRoot.tasksModelRef && toolTipRoot.modelIndex) {
                        toolTipRoot.tasksModelRef.requestActivate(toolTipRoot.modelIndex);
                    }
                }
            }
        }

        // SmartLauncher progress bar (when app is actively rendering / exporting / downloading / copying)
        ColumnLayout {
            visible: toolTipRoot.showProgressRow
            Layout.fillWidth: true
            Layout.topMargin: Kirigami.Units.smallSpacing
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            spacing: 4

            RowLayout {
                Layout.fillWidth: true
                PlasmaComponents3.Label {
                    Layout.fillWidth: true
                    text: toolTipRoot.smartProgressVisible ? i18n("Working…") : i18n("Done")
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    opacity: 0.78
                }
                PlasmaComponents3.Label {
                    text: toolTipRoot.smartProgressVisible
                        ? i18n("%1%", Math.round(Math.max(0, Math.min(1, toolTipRoot.smartProgress)) * 100))
                        : i18n("100%")
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    font.bold: true
                    opacity: 0.88
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 5
                radius: 2.5
                color: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.16)
                clip: true

                Rectangle {
                    width: parent.width * (toolTipRoot.smartProgressVisible
                        ? Math.max(0.0, Math.min(1.0, toolTipRoot.smartProgress))
                        : 1.0)
                    height: parent.height
                    radius: parent.radius
                    color: toolTipRoot.smartProgressVisible
                        ? Kirigami.Theme.highlightColor
                        : Kirigami.Theme.positiveTextColor

                    Behavior on width {
                        enabled: toolTipRoot.durationFactor > 0
                        NumberAnimation {
                            duration: Math.round(140 * toolTipRoot.durationFactor)
                            easing.type: Easing.OutCubic
                        }
                    }
                }
            }
        }

        // Subtle divider between preview / window list and MPRIS media controls
        Rectangle {
            visible: toolTipRoot.hasMpris && (toolTipRoot.canShowSingleThumbnail || toolTipRoot.canShowGroupCards)
            Layout.fillWidth: true
            Layout.topMargin: Kirigami.Units.mediumSpacing
            Layout.bottomMargin: Kirigami.Units.smallSpacing
            implicitHeight: 1
            color: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.14)
        }

        // MPRIS Media Controls (when app is an active media player)
        RowLayout {
            visible: toolTipRoot.hasMpris
            Layout.fillWidth: true
            Layout.topMargin: Kirigami.Units.smallSpacing
            Layout.bottomMargin: Kirigami.Units.smallSpacing
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            spacing: Kirigami.Units.mediumSpacing

            Rectangle {
                visible: toolTipRoot.mprisArtUrl.length > 0 && albumArtImage.status === Image.Ready
                Layout.preferredWidth: 40
                Layout.preferredHeight: 40
                radius: 6
                color: "transparent"
                clip: true

                Image {
                    id: albumArtImage
                    anchors.fill: parent
                    source: toolTipRoot.mprisArtUrl
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    smooth: true
                    sourceSize: Qt.size(80, 80)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                PlasmaComponents3.Label {
                    Layout.fillWidth: true
                    text: toolTipRoot.mprisTrack
                    visible: text.length > 0
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    font.bold: true
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }
                PlasmaComponents3.Label {
                    Layout.fillWidth: true
                    text: toolTipRoot.mprisArtist
                    visible: text.length > 0
                    opacity: 0.72
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }
            }

            PlasmaComponents3.ToolButton {
                icon.name: "media-skip-backward"
                display: PlasmaComponents3.AbstractButton.IconOnly
                flat: true
                enabled: Boolean(toolTipRoot.mprisPlayer && toolTipRoot.mprisPlayer.canGoPrevious)
                onClicked: {
                    if (toolTipRoot.mprisPlayer) {
                        toolTipRoot.mprisPlayer.Previous();
                    }
                }
            }
            PlasmaComponents3.ToolButton {
                icon.name: toolTipRoot.mprisPlaying ? "media-playback-pause" : "media-playback-start"
                display: PlasmaComponents3.AbstractButton.IconOnly
                flat: true
                enabled: Boolean(toolTipRoot.mprisPlayer
                    && (toolTipRoot.mprisPlaying ? toolTipRoot.mprisPlayer.canPause : toolTipRoot.mprisPlayer.canPlay))
                onClicked: {
                    if (toolTipRoot.mprisPlayer) {
                        if (toolTipRoot.mprisPlaying) {
                            toolTipRoot.mprisPlayer.Pause();
                        } else {
                            toolTipRoot.mprisPlayer.Play();
                        }
                    }
                }
            }
            PlasmaComponents3.ToolButton {
                icon.name: "media-skip-forward"
                display: PlasmaComponents3.AbstractButton.IconOnly
                flat: true
                enabled: Boolean(toolTipRoot.mprisPlayer && toolTipRoot.mprisPlayer.canGoNext)
                onClicked: {
                    if (toolTipRoot.mprisPlayer) {
                        toolTipRoot.mprisPlayer.Next();
                    }
                }
            }
        }
    }
}
