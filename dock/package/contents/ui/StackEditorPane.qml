// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// Edits ONE stack: name, icon and apps. No Fluctus imports and no copy of the data: it shows what
// it is given and sends every change to `editor` (StackEditor) at once, addressed by stack id and
// storage id, so a change made elsewhere (a drag-in on the dock) can never be overwritten.
//   editor       StackEditor: renameStack, setStackIcon, removeApp, moveApp, addApps, lastError
//   appsModel    StackAppsModel of this stack (`display`, `decoration`, `storageId`, `count`)
//   pickerModel  AppPickerModel for the "Add apps" dialog
ColumnLayout {
    id: pane

    required property var editor
    required property string stackId
    required property string stackName
    required property string stackIcon
    required property var appsModel
    required property var pickerModel

    spacing: Kirigami.Units.smallSpacing

    Kirigami.InlineMessage {
        Layout.fillWidth: true
        type: Kirigami.MessageType.Error
        visible: pane.editor && pane.editor.lastError.length > 0
        text: pane.editor ? pane.editor.lastError : ""
    }

    Kirigami.FormLayout {
        Layout.fillWidth: true

        RowLayout {
            Kirigami.FormData.label: i18n("Name:")
            QQC2.TextField {
                id: nameField
                Layout.fillWidth: true
                Layout.maximumWidth: Kirigami.Units.gridUnit * 16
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

        Kirigami.Separator {
            Kirigami.FormData.isSection: true
            Kirigami.FormData.label: i18n("Apps")
        }
    }

    Kirigami.PlaceholderMessage {
        Layout.fillWidth: true
        visible: pane.appsModel && pane.appsModel.count === 0
        text: i18n("This stack is empty")
        explanation: i18n("Add apps here, or drag them onto the stack in the dock.")
    }

    Repeater {
        model: pane.appsModel

        delegate: RowLayout {
            id: appRow

            required property int index
            required property string display
            required property var decoration
            required property string storageId

            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Kirigami.Icon {
                source: appRow.decoration
                fallback: "application-x-executable"
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
            }
            QQC2.Label {
                Layout.fillWidth: true
                text: appRow.display
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            QQC2.ToolButton {
                icon.name: "go-up"
                enabled: appRow.index > 0
                display: QQC2.AbstractButton.IconOnly
                text: i18n("Move up")
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: pane.editor.moveApp(pane.stackId, appRow.storageId, appRow.index - 1)
            }
            QQC2.ToolButton {
                icon.name: "go-down"
                enabled: appRow.index < pane.appsModel.count - 1
                display: QQC2.AbstractButton.IconOnly
                text: i18n("Move down")
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: pane.editor.moveApp(pane.stackId, appRow.storageId, appRow.index + 1)
            }
            QQC2.ToolButton {
                icon.name: "list-remove"
                display: QQC2.AbstractButton.IconOnly
                text: i18n("Remove from stack")
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: pane.editor.removeApp(pane.stackId, appRow.storageId)
            }
        }
    }

    QQC2.Button {
        icon.name: "list-add"
        text: i18n("Add apps…")
        onClicked: addAppsDialog.open()
    }

    Kirigami.Dialog {
        id: addAppsDialog
        title: i18n("Add apps to “%1”", pane.stackName)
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
