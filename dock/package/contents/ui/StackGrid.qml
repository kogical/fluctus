// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PlasmaComponents
import org.kde.plasma.extras as PlasmaExtras

// The stack popup's content: the stack's name above a grid of app icons. No backdrop and no
// Fluctus-specific imports, so a desktop widget can reuse it. The model needs the roles
// `display`, `decoration` and `storageId` and a `count` property (StackAppsModel). Launching and
// removing are signals: the host decides what they do.
Item {
    id: stack

    required property string title
    required property var model
    property bool open: false
    // Per-stack settings. An unknown value behaves like the default.
    property string iconSizeName: "large"
    property string titleSizeName: "large"
    property int fixedColumns: 0 // 0: choose from the number of apps
    /// A cell was activated (click, Return/Enter): launch the app at `row`.
    signal launchRequested(int row)
    /// "Remove from stack" was chosen for this storage id.
    signal removeRequested(string storageId)

    readonly property int count: model ? model.count : 0
    // A fixed number of columns (2 to 6), or else roughly square: 2 to 5 columns. Either way it
    // scrolls after 4 rows. An empty stack always gets 3 x 2 cells so that its message fits.
    readonly property int columns: count === 0 ? 3
        : fixedColumns >= 2 && fixedColumns <= 6 ? fixedColumns
        : count <= 2 ? 2 : Math.min(5, Math.max(3, Math.ceil(Math.sqrt(count))))
    readonly property int rows: count === 0 ? 2 : Math.min(4, Math.ceil(count / columns))
    readonly property int margin: Kirigami.Units.largeSpacing
    readonly property int iconSize: {
        switch (iconSizeName) {
        case "small":
            return Kirigami.Units.iconSizes.small;
        case "medium":
            return Kirigami.Units.iconSizes.medium;
        case "huge":
            return Kirigami.Units.iconSizes.huge;
        default:
            return Kirigami.Units.iconSizes.large;
        }
    }
    // Heading levels 5, 2 and 1: the others are too alike to tell apart.
    readonly property int titleLevel: titleSizeName === "small" ? 5 : titleSizeName === "medium" ? 2 : 1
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

    // The right-click menu for one app.
    function openMenu(item, storageId, x, y) {
        appMenu.storageId = storageId;
        appMenu.visualParent = item;
        appMenu.open(x, y);
    }
    PlasmaExtras.Menu {
        id: appMenu
        property string storageId

        PlasmaExtras.MenuItem {
            text: i18n("Remove from stack")
            icon: "list-remove"
            onClicked: stack.removeRequested(appMenu.storageId)
        }
    }

    // Start fresh each time the popup opens, ready for the arrow keys.
    function reset() {
        grid.currentIndex = -1;
        grid.positionViewAtBeginning();
        grid.forceActiveFocus();
    }
    onOpenChanged: if (open) {
        Qt.callLater(reset);
    } else {
        appMenu.close();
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
            level: stack.titleLevel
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

            // With nothing selected, any arrow key starts at the first app.
            Keys.onPressed: event => {
                if (currentIndex < 0 && count > 0
                        && [Qt.Key_Up, Qt.Key_Down, Qt.Key_Left, Qt.Key_Right].includes(event.key)) {
                    currentIndex = 0;
                    event.accepted = true;
                }
            }
            Keys.onReturnPressed: stack.launch(currentIndex)
            Keys.onEnterPressed: stack.launch(currentIndex)
            Keys.onMenuPressed: if (currentItem) {
                stack.openMenu(currentItem, currentItem.storageId, 0, currentItem.height);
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
                            stack.openMenu(cell, cell.storageId, mouse.x, mouse.y);
                        } else {
                            stack.launch(cell.index);
                        }
                    }
                }
            }
        }
    }
}
