// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCM
import org.kde.plasma.plasmoid

// The stacks of this dock. Unlike the other pages it has no `cfg_` properties: stacks are owned
// by the C++ applet and can change while this dialog is open (dragging an app onto a stack), so
// every action here is applied and saved at once through the applet's StackEditor, addressed by
// stack id. The page keeps no copy of the stacks, only which one is selected.
KCM.SimpleKCM {
    id: page

    readonly property var editor: Plasmoid.stackEditor
    readonly property var stackList: Plasmoid.stackListModel
    property string selectedId: ""

    // Keeps a valid selection: the first stack when nothing is selected or the selected one is gone.
    function ensureSelection() {
        if (!stackList || stackList.count === 0) {
            selectedId = "";
            return;
        }
        if (stackList.stackNameOf(selectedId).length === 0) {
            selectedId = stackList.stackIdAt(0);
        }
    }

    function selectedName() {
        return stackList.stackNameOf(selectedId);
    }

    Component.onCompleted: ensureSelection()
    Connections {
        target: page.stackList
        function onCountChanged() {
            page.ensureSelection();
        }
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        ConfigHint {
            text: i18n("Changes on this page are saved immediately; Apply and Cancel do not affect them.")
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Flow {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                Repeater {
                    model: page.stackList
                    delegate: QQC2.Button {
                        required property var model

                        text: model.display
                        icon.name: model.StackIcon.length > 0 ? model.StackIcon : "view-app-grid"
                        checkable: true
                        checked: model.StackId === page.selectedId
                        onClicked: page.selectedId = model.StackId
                    }
                }
            }

            QQC2.Button {
                icon.name: "list-add"
                text: i18n("New stack…")
                onClicked: {
                    newNameField.text = "";
                    newIconButton.iconName = "";
                    newStackDialog.open();
                    newNameField.forceActiveFocus();
                }
            }
        }

        Kirigami.PlaceholderMessage {
            Layout.fillWidth: true
            visible: page.stackList && page.stackList.count === 0
            text: i18n("No stacks yet")
            explanation: i18n("A stack groups apps under one icon on the dock.")
        }

        Repeater {
            model: page.stackList
            delegate: Loader {
                id: holder
                required property var model

                Layout.fillWidth: true
                // Only the selected stack builds its pane (and its app list for the picker).
                active: holder.model.StackId === page.selectedId
                visible: active

                sourceComponent: ColumnLayout {
                    spacing: Kirigami.Units.largeSpacing

                    StackEditorPane {
                        Layout.fillWidth: true
                        editor: page.editor
                        stackId: holder.model.StackId
                        stackName: holder.model.display
                        stackIcon: holder.model.StackIcon
                        appsModel: Plasmoid.stackAppsModel(holder.model.StackId)
                        pickerModel: Plasmoid.appPickerModel(holder.model.StackId)
                    }

                    // Shown for a stack whose anchor is not among the dock's pins (it was unpinned,
                    // or pinning failed). Pins the anchor again, like creating the stack did.
                    QQC2.Button {
                        readonly property bool pinned: {
                            void(Plasmoid.stacksRevision);
                            return Plasmoid.isStackPinned(holder.model.StackId, Plasmoid.configuration.launchers);
                        }
                        visible: !pinned
                        icon.name: "pin"
                        text: i18n("Pin to dock")
                        onClicked: page.editor.requestPin(holder.model.StackId)
                    }

                    QQC2.Button {
                        icon.name: "edit-delete"
                        text: i18n("Delete stack…")
                        onClicked: {
                            deleteDialog.title = i18n("Delete stack “%1”?", page.selectedName());
                            deleteDialog.open();
                        }
                    }
                }
            }
        }
    }

    Kirigami.Dialog {
        id: newStackDialog
        title: i18n("New stack")
        standardButtons: Kirigami.Dialog.NoButton
        preferredWidth: Kirigami.Units.gridUnit * 22

        customFooterActions: [
            Kirigami.Action {
                text: i18n("Create")
                icon.name: "list-add"
                enabled: newNameField.text.trim().length > 0
                onTriggered: {
                    // The new stack is pinned at the end of the dock by the applet.
                    const id = page.editor.createStack(newNameField.text, newIconButton.iconName);
                    if (id.length > 0) {
                        page.selectedId = id;
                        newStackDialog.close();
                    }
                }
            },
            Kirigami.Action {
                text: i18n("Cancel")
                icon.name: "dialog-cancel"
                onTriggered: newStackDialog.close()
            }
        ]

        Kirigami.FormLayout {
            QQC2.TextField {
                id: newNameField
                Kirigami.FormData.label: i18n("Name:")
                placeholderText: i18n("For example, Work")
                // Enter creates the stack; accepting the key keeps it from reaching the
                // settings dialog's default OK button.
                function createFromEnter(event) {
                    if (text.trim().length > 0) {
                        newStackDialog.customFooterActions[0].trigger();
                    }
                    event.accepted = true;
                }
                Keys.onReturnPressed: event => createFromEnter(event)
                Keys.onEnterPressed: event => createFromEnter(event)
            }
            StackIconButton {
                id: newIconButton
                Kirigami.FormData.label: i18n("Icon (optional):")
                onIconPicked: name => iconName = name
            }
        }
    }

    Kirigami.PromptDialog {
        id: deleteDialog
        title: i18n("Delete stack?")
        subtitle: i18n("This removes the stack and its icon from the dock. The apps in it stay installed and are not changed.")
        standardButtons: Kirigami.Dialog.Cancel
        customFooterActions: [
            Kirigami.Action {
                text: i18n("Delete stack")
                icon.name: "edit-delete"
                onTriggered: {
                    page.editor.deleteStack(page.selectedId);
                    deleteDialog.close();
                }
            }
        ]
    }
}
