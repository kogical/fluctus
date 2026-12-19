// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// Edits ONE stack's content: name, icon and apps. (Its settings are on the page.) No Fluctus
// imports and no copy of the data: it shows what it is given and sends every change to `editor`
// (StackEditor) at once, addressed by stack id and storage id, so a change made elsewhere (a
// drag-in on the dock) can never be overwritten.
//   editor        StackEditor: renameStack, setStackIcon, removeApp, moveApp, addApps
//   appsModel     StackAppsModel of this stack (`display`, `decoration`, `storageId`, `count`)
//   pickerModel   AppPickerModel for the "Add apps" dialog
ColumnLayout {
    id: pane

    required property var editor
    required property string stackId
    required property string stackName
    required property string stackIcon
    required property var appsModel
    required property var pickerModel
    property bool pinned: true
    /// How wide the wide fields are (the page fits it to the space it has).
    property real controlWidth: Kirigami.Units.gridUnit * 20
    /// The form, so the page can line its other forms up with it.
    readonly property alias form: form

    signal pinRequested()
    signal deleteRequested()

    spacing: Kirigami.Units.smallSpacing

    Kirigami.InlineMessage {
        Layout.fillWidth: true
        type: Kirigami.MessageType.Error
        visible: pane.editor && pane.editor.lastError.length > 0
        text: pane.editor ? pane.editor.lastError : ""
    }

    Kirigami.FormLayout {
        id: form
        Layout.fillWidth: true
        wideMode: true

        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Name and Apps")
        }

        RowLayout {
            Kirigami.FormData.label: i18n("Name:")
            QQC2.TextField {
                id: nameField
                Layout.preferredWidth: Math.min(pane.controlWidth, Kirigami.Units.gridUnit * 16)
                text: pane.stackName
                // Last text handed to renameStack(), so Enter followed by the focus-loss
                // editingFinished never saves the same name twice.
                property string committedText: pane.stackName
                function commit() {
                    const trimmed = text.trim();
                    if (trimmed === pane.stackName || trimmed === committedText) {
                        return;
                    }
                    committedText = trimmed;
                    // A rejected name (blank) puts the stored one back.
                    if (!pane.editor.renameStack(pane.stackId, text)) {
                        text = pane.stackName;
                        committedText = pane.stackName;
                    }
                }
                // Accept Enter here so it does not reach the settings dialog's default OK button.
                Keys.onReturnPressed: event => {
                    commit();
                    event.accepted = true;
                }
                Keys.onEnterPressed: event => {
                    commit();
                    event.accepted = true;
                }
                onEditingFinished: commit()
            }
            // Follows the stack when it is renamed elsewhere, unless the user is typing.
            Connections {
                target: pane
                function onStackNameChanged() {
                    nameField.committedText = pane.stackName;
                    if (!nameField.activeFocus) {
                        nameField.text = pane.stackName;
                    }
                }
            }
        }

        StackIconButton {
            Kirigami.FormData.label: i18n("Icon:")
            iconName: pane.stackIcon
            onIconPicked: name => pane.editor.setStackIcon(pane.stackId, name)
        }

        // Same list as the Context Menu page: drag the handle or use the arrows to reorder.
        QQC2.Frame {
            Kirigami.FormData.label: i18n("Apps:")
            Layout.fillWidth: true
            Layout.preferredWidth: pane.controlWidth
            Layout.maximumWidth: pane.controlWidth
            visible: appsList.count > 0
            padding: 1

            contentItem: ListView {
                id: appsList
                implicitHeight: contentHeight
                interactive: false
                clip: true
                model: pane.appsModel

                function move(from, to) {
                    pane.editor.moveApp(pane.stackId, pane.appsModel.storageIdAt(from), to);
                }

                moveDisplaced: Transition {
                    YAnimator {
                        duration: Kirigami.Units.shortDuration
                        easing.type: Easing.InOutQuad
                    }
                }

                // Kirigami.ListItemDragHandle needs `listItem` inside the delegate and the context
                // `index`/`model` (not required properties).
                delegate: Item {
                    id: wrapper
                    width: appsList.width
                    height: row.implicitHeight

                    QQC2.ItemDelegate {
                        id: row
                        width: wrapper.width
                        hoverEnabled: false
                        down: false

                        contentItem: RowLayout {
                            spacing: Kirigami.Units.smallSpacing

                            Kirigami.ListItemDragHandle {
                                listItem: row
                                listView: appsList
                                onMoveRequested: (oldIndex, newIndex) => appsList.move(oldIndex, newIndex)
                            }
                            Kirigami.Icon {
                                source: model.decoration
                                fallback: "application-x-executable"
                                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: model.display
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }
                            QQC2.ToolButton {
                                icon.name: "arrow-up"
                                enabled: index > 0
                                display: QQC2.AbstractButton.IconOnly
                                text: i18n("Move Up")
                                QQC2.ToolTip.text: text
                                QQC2.ToolTip.visible: hovered
                                onClicked: appsList.move(index, index - 1)
                            }
                            QQC2.ToolButton {
                                icon.name: "arrow-down"
                                enabled: index < appsList.count - 1
                                display: QQC2.AbstractButton.IconOnly
                                text: i18n("Move Down")
                                QQC2.ToolTip.text: text
                                QQC2.ToolTip.visible: hovered
                                onClicked: appsList.move(index, index + 1)
                            }
                            QQC2.ToolButton {
                                icon.name: "list-remove"
                                display: QQC2.AbstractButton.IconOnly
                                text: i18n("Remove from Stack")
                                QQC2.ToolTip.text: text
                                QQC2.ToolTip.visible: hovered
                                onClicked: pane.editor.removeApp(pane.stackId, model.storageId)
                            }
                        }
                    }
                }
            }
        }

        QQC2.Label {
            Kirigami.FormData.label: i18n("Apps:")
            visible: pane.appsModel && pane.appsModel.count === 0
            text: i18n("None yet. Add some here, or drag them onto the stack in the dock.")
            wrapMode: Text.WordWrap
            // A wrapped label asks for its one-line width; that would widen the form.
            Layout.preferredWidth: pane.controlWidth
            Layout.maximumWidth: pane.controlWidth
        }

        RowLayout {
            spacing: Kirigami.Units.smallSpacing
            QQC2.Button {
                icon.name: "list-add"
                text: i18n("Add Apps…")
                onClicked: addAppsDialog.open()
            }
            // For a stack whose icon is not among the dock's pins (it was unpinned).
            QQC2.Button {
                visible: !pane.pinned
                icon.name: "pin"
                text: i18n("Pin to Dock")
                onClicked: pane.pinRequested()
            }
            QQC2.Button {
                icon.name: "edit-delete"
                text: i18n("Delete Stack…")
                onClicked: pane.deleteRequested()
            }
        }
    }

    Kirigami.Dialog {
        id: addAppsDialog
        title: i18n("Add Apps to “%1”", pane.stackName)
        preferredWidth: Kirigami.Units.gridUnit * 26
        preferredHeight: Kirigami.Units.gridUnit * 28
        standardButtons: Kirigami.Dialog.Close
        onOpened: picker.focusSearch()

        AppPicker {
            id: picker
            model: pane.pickerModel
            onAppChosen: storageId => pane.editor.addApps(pane.stackId, [storageId])
        }
    }
}
