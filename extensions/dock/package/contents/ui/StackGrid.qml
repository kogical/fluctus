// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PlasmaComponents
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.extras as PlasmaExtras

// An open stack: its name above a grid of app icons. No backdrop and no Fluctus-specific
// imports, so a desktop widget can reuse it. The model needs the roles `display`, `decoration`,
// `storageId`, `description` and `launcherUrl` and a `count` property (StackAppsModel). Every
// action is a signal or a host-supplied function: the host decides what they do.
Item {
    id: stack

    required property string title
    required property var model
    property string stackId: ""
    property bool open: false
    /// 0 small, 1 medium, 2 large, 3 huge icons.
    property int iconSizeIndex: 2
    /// 0 picks the number of columns from the number of apps; 2 to 6 fixes it.
    property int fixedColumns: 0
    /// Number the first nine apps, for picking one with the 1-9 keys.
    property bool showNumbers: false
    /// The host sets this while its menu for an app is open (it keeps the stack open meanwhile).
    property bool menuOpen: false

    /// A cell was activated (click, Return/Enter): launch the app at `row`.
    signal launchRequested(int row)
    /// Right click or the Menu key on an app: the host opens its menu for `cell` (an item with
    /// `index`, `display`, `storageId` and `launcherUrl`, to open the menu at).
    signal menuRequested(var cell)
    /// Esc was pressed.
    signal closeRequested()

    readonly property int count: model ? model.count : 0
    // Roughly square: 2 to 5 columns, scrolling after 4 rows. An empty stack always gets 3 x 2
    // cells so that its message fits.
    readonly property int columns: count === 0 ? 3
        : fixedColumns >= 2 && fixedColumns <= 6 ? fixedColumns
        : count <= 2 ? 2 : Math.min(5, Math.max(3, Math.ceil(Math.sqrt(count))))
    readonly property int rows: count === 0 ? 2 : Math.min(4, Math.ceil(count / columns))
    readonly property int margin: Kirigami.Units.largeSpacing
    readonly property int iconSize: iconSizeIndex <= 0 ? Kirigami.Units.iconSizes.small
        : iconSizeIndex === 1 ? Kirigami.Units.iconSizes.medium
        : iconSizeIndex === 2 ? Kirigami.Units.iconSizes.large
        : Kirigami.Units.iconSizes.huge
    // Everything in a cell apart from the icon: two label lines and three small gaps.
    readonly property int labelSpace: 2 * Math.ceil(labelMetrics.height) + 3 * Kirigami.Units.smallSpacing

    // Fixed to the content, so the popup is exactly as big as the grid.
    Layout.minimumWidth: column.implicitWidth + 2 * margin
    Layout.minimumHeight: column.implicitHeight + 2 * margin
    Layout.preferredWidth: Layout.minimumWidth
    Layout.preferredHeight: Layout.minimumHeight
    Layout.maximumWidth: Layout.minimumWidth
    Layout.maximumHeight: Layout.minimumHeight
    implicitWidth: Layout.minimumWidth
    implicitHeight: Layout.minimumHeight

    function launch(row) {
        if (row < 0 || row >= count) {
            return;
        }
        launchRequested(row);
    }

    // Start fresh each time the popup opens, ready for the arrow keys.
    function reset() {
        grid.currentIndex = -1;
        grid.positionViewAtBeginning();
        grid.forceActiveFocus();
    }
    onOpenChanged: if (open) {
        Qt.callLater(reset);
    }
    Component.onCompleted: Qt.callLater(reset)

    // The height of one line of an app's label.
    FontMetrics {
        id: labelMetrics
        font: Kirigami.Theme.defaultFont
    }

    ColumnLayout {
        id: column
        anchors.centerIn: parent
        spacing: Kirigami.Units.smallSpacing

        PlasmaExtras.Heading {
            Layout.fillWidth: true
            Layout.preferredWidth: grid.Layout.preferredWidth
            level: 1
            font.weight: Font.DemiBold
            text: stack.title
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }

        GridView {
            id: grid

            Layout.preferredWidth: stack.columns * cellWidth
            // The empty message needs the same room whatever the icon size.
            Layout.preferredHeight: stack.count === 0
                ? stack.rows * (Kirigami.Units.iconSizes.large + stack.labelSpace)
                : stack.rows * cellHeight
            cellWidth: Math.round(Kirigami.Units.gridUnit * 5.5)
            cellHeight: stack.iconSize + stack.labelSpace

            model: stack.model
            currentIndex: -1
            clip: true
            keyNavigationEnabled: true
            boundsBehavior: Flickable.StopAtBounds
            highlight: PlasmaExtras.Highlight {}
            highlightMoveDuration: 0

            // 1-9 launch that app; with nothing selected, any arrow key starts at the first app.
            Keys.onPressed: event => {
                if (event.key >= Qt.Key_1 && event.key <= Qt.Key_9) {
                    stack.launch(event.key - Qt.Key_1);
                    event.accepted = true;
                } else if (currentIndex < 0 && count > 0
                        && [Qt.Key_Up, Qt.Key_Down, Qt.Key_Left, Qt.Key_Right].includes(event.key)) {
                    currentIndex = 0;
                    event.accepted = true;
                }
            }
            Keys.onEscapePressed: stack.closeRequested()
            Keys.onReturnPressed: stack.launch(currentIndex)
            Keys.onEnterPressed: stack.launch(currentIndex)
            Keys.onMenuPressed: if (currentItem) {
                stack.menuRequested(currentItem);
            }

            PlasmaComponents.ScrollBar.vertical: PlasmaComponents.ScrollBar {}

            PlasmaExtras.PlaceholderMessage {
                parent: grid // not the scrolling content, which is empty here
                anchors.centerIn: parent
                width: parent.width
                visible: stack.count === 0
                iconName: "folder-applications"
                text: i18n("No apps in this stack")
            }

            delegate: Item {
                id: cell

                required property int index
                required property string display
                required property var decoration
                required property string storageId
                required property string description
                required property url launcherUrl

                width: grid.cellWidth
                height: grid.cellHeight
                Accessible.role: Accessible.Button
                Accessible.name: display
                Accessible.onPressAction: stack.launch(index)

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: Kirigami.Units.smallSpacing
                    spacing: Kirigami.Units.smallSpacing

                    Kirigami.Icon {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: stack.iconSize
                        Layout.preferredHeight: stack.iconSize
                        source: cell.decoration
                        // A name the icon theme cannot resolve shows a placeholder, not a gap.
                        fallback: "application-x-executable"
                        animated: false
                    }
                    PlasmaComponents.Label {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        text: cell.display
                        textFormat: Text.PlainText
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignTop
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                }

                // Its 1-9 key, in the corner.
                PlasmaComponents.Label {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.margins: Kirigami.Units.smallSpacing
                    visible: stack.showNumbers && cell.index < 9
                    text: cell.index + 1
                    font: Kirigami.Theme.smallFont
                    opacity: 0.7
                }

                // The full name (the label may be cut short) and what the app is. The mouse area
                // sits inside it, so the tooltip still sees the hover.
                PlasmaCore.ToolTipArea {
                    anchors.fill: parent
                    mainText: cell.display
                    subText: cell.description
                    interactive: false

                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        onEntered: grid.currentIndex = cell.index
                        onExited: if (grid.currentIndex === cell.index) {
                            grid.currentIndex = -1;
                        }
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: mouse => {
                            if (mouse.button === Qt.RightButton) {
                                stack.menuRequested(cell);
                            } else {
                                stack.launch(cell.index);
                            }
                        }
                    }
                }
            }
        }
    }
}
